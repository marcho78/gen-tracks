//! The queue thread owns every prepared worker. UI commands never carry process
//! IDs. Only the worker handle created here is allowed to unload the model.
use super::{Driver, Flash, Library, Notify, Report, Session, Step, drain_ready};
use crate::{
    domain::{MODELS, Recipe},
    local,
};
use anyhow::{Context, Result, ensure};
use rusqlite::TransactionBehavior::Immediate;
use serde::Deserialize;
use serde_json::json;
use std::{
    path::Path,
    sync::{
        atomic::{AtomicU64, Ordering},
        mpsc::{Receiver, RecvTimeoutError},
    },
    time::{Duration, Instant},
};

const IDLE: Duration = Duration::from_secs(120);

#[derive(Debug, Deserialize, Clone, Copy, PartialEq, Eq)]
#[serde(rename_all = "camelCase")]
pub enum Operation {
    Start,
    Stop,
    Restart,
}

pub enum Request {
    Queue,
    Prepare { model: String, epoch: u64 },
    Release,
}

pub use crate::process::memory_failure;

pub fn control(
    lib: &mut Library,
    op: Operation,
    model: &str,
    job: Option<i64>,
    epoch: &AtomicU64,
) -> Result<Request> {
    ensure!(
        MODELS.iter().any(|m| m.0 == model),
        "Choose a local music model."
    );
    if let Some(job) = job {
        ensure!(op != Operation::Start, "This model is already rendering.");
        // Compare the exact take at execution time. A stale button must never
        // affect the next job, even when both takes use the same model.
        let tx = lib.db.transaction_with_behavior(Immediate)?;
        let update = if op == Operation::Restart {
            "state='queued',stage='',progress=0,started=0,finished=0,error='',position=(SELECT min(position)-1 FROM jobs)"
        } else {
            "state='canceling'"
        };
        let n=tx.execute(&format!("UPDATE jobs SET {update}
            WHERE id=?1 AND json_extract(recipe,'$.model')=?2 AND state='running' AND stage<>'saving'"),
            rusqlite::params![job,model])?;
        ensure!(
            n == 1,
            "This take has finished or is being saved. Refresh the queue."
        );
        if op == Operation::Stop {
            tx.execute("INSERT INTO settings(key,value) VALUES('paused','true') ON CONFLICT(key) DO UPDATE SET value='true'",[])?;
        }
        tx.commit()?;
        return Ok(Request::Queue);
    }
    if op == Operation::Stop {
        epoch.fetch_add(1, Ordering::SeqCst);
        return Ok(Request::Release);
    }
    // The prepared worker can still own the target's memory. Only check
    // its installation here. Prepared::new rechecks hardware after release.
    lib.config()?.check_setup(model)?;
    ensure!(
        !lib.db.query_row(
            "SELECT EXISTS(SELECT 1 FROM jobs WHERE state IN ('running','canceling'))",
            [],
            |r| r.get::<_, bool>(0)
        )?,
        "Wait for the current render to finish first."
    );
    Ok(Request::Prepare {
        model: model.to_owned(),
        epoch: epoch.fetch_add(1, Ordering::SeqCst) + 1,
    })
}

struct Prepared {
    session: Session,
    lock: local::RenderLock,
    since: Instant,
    epoch: u64,
}
impl Prepared {
    fn new(dir: &Path, model: &str, epoch: u64, report: &mut Report<'_>) -> Result<Self> {
        let lib = Library::open(dir)?;
        let cfg = lib.config()?;
        cfg.check(model)?;
        let lock = local::gpu_lock(&lib)?
            .context("Another task is using the local renderer. Try again once it finishes.")?;
        let recipe = Recipe {
            model: model.into(),
            settings: Some(lib.saved_tuning(model)?),
            ..Default::default()
        };
        let identity = (
            cfg.models.clone(),
            model.to_owned(),
            recipe.tuning().thinking,
        );
        let driver = if model == "flash" {
            Driver::Flash(Box::new(Flash::launch(&cfg, dir, report)?))
        } else if crate::models::single_take(model) {
            let mut helper = crate::models::music::start(&lib, &cfg, model)?;
            helper.prepare(report)?;
            Driver::SingleTake(Some(helper))
        } else {
            let step = Step::launch(&cfg, &recipe, dir)?;
            step.ready(report)?;
            Driver::Step(step)
        };
        report("", 0.)?;
        Ok(Self {
            session: Session { identity, driver },
            lock,
            since: Instant::now(),
            epoch,
        })
    }
    fn check(&self) -> Result<()> {
        match &self.session.driver {
            Driver::Flash(model) => model.check(),
            Driver::SingleTake(Some(helper)) => helper.check(),
            Driver::Step(model) => model.check(),
            _ => Ok(()),
        }
    }
}

pub fn serve(dir: &Path, work: Receiver<Request>, epoch: &AtomicU64, notify: &Notify<'_>) {
    serve_until(dir, work, epoch, notify, IDLE)
}
fn serve_until(
    dir: &Path,
    work: Receiver<Request>,
    epoch: &AtomicU64,
    notify: &Notify<'_>,
    max_idle: Duration,
) {
    let mut ready: Option<Prepared> = None;
    let idle = |v| notify(json!({"event":"modelState","model":"","state":"idle","epoch":v}));
    loop {
        let request = if let Some(warm) = &ready {
            match work.recv_timeout(Duration::from_millis(500)) {
                Ok(next) => next,
                Err(RecvTimeoutError::Disconnected) => return,
                Err(RecvTimeoutError::Timeout) => {
                    let check = warm.check();
                    if check.is_err() || warm.since.elapsed() >= max_idle {
                        let model = warm.session.identity.1.clone();
                        let version = warm.epoch;
                        ready = None;
                        idle(version);
                        if let Err(error) = check {
                            notify(
                                json!({"event":"modelFailure","model":model,"message":format!("{error:#}")}),
                            );
                        }
                    }
                    continue;
                }
            }
        } else if let Ok(next) = work.recv() {
            next
        } else {
            return;
        };
        match request {
            Request::Release => {
                ready = None;
                // The controller already marked this request released. Do not
                // clear a subsequent Start that is waiting in the channel.
                idle(0);
            }
            Request::Prepare {
                model,
                epoch: version,
            } => {
                if version != epoch.load(Ordering::SeqCst) {
                    continue;
                }
                if ready.take().is_some() {
                    crate::models::gguf::rescan();
                }
                notify(json!({"event":"modelState","model":model,"state":"starting"}));
                let begin = Instant::now();
                let prepared = Prepared::new(dir, &model, version, &mut |_, _| {
                    ensure!(epoch.load(Ordering::SeqCst) == version, "Canceled");
                    ensure!(
                        begin.elapsed() < Duration::from_secs(600),
                        "Model startup timed out."
                    );
                    Ok(())
                });
                if version != epoch.load(Ordering::SeqCst) {
                    continue;
                }
                match prepared {
                    Ok(handle) => {
                        ready = Some(handle);
                        notify(
                            json!({"event":"modelState","model":model,"state":"ready","seconds":max_idle.as_secs()}),
                        );
                    }
                    Err(error) => {
                        idle(version);
                        notify(
                            json!({"event":"modelFailure","model":model,"message":format!("{error:#}"),"blocked":error.is::<crate::process::DeviceBlocked>()}),
                        );
                    }
                }
            }
            Request::Queue => {
                let prepared = ready.take().map(|p| {
                    idle(p.epoch);
                    (p.session, p.lock)
                });
                match drain_ready(dir, notify, prepared) {
                    Ok(true) => notify(json!({"event":"queue"})),
                    Ok(false) => notify(json!({"event":"renderBusy"})),
                    Err(error) => notify(json!({"event":"error","message":format!("{error:#}")})),
                }
            }
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    use crate::{config::Config, models::gguf::TEST_CUDA_READING};
    use serde_json::Value;
    use std::{fs, os::unix::fs::PermissionsExt, path::PathBuf, sync::mpsc, thread};

    fn assert_released(lib: &Library) -> Result<()> {
        ensure!(
            local::gpu_lock(lib)?.is_some(),
            "The worker kept the render lock."
        );
        Ok(())
    }

    const FREE_GPU: &str = "Test GPU, 7800, 8192";

    // A private, loopback-only worker reports readiness exactly like Flash.
    // Never read the user's configuration, load weights or generate music.
    fn test_flash(dir: &Path) -> Result<(Library, PathBuf)> {
        let lib = Library::open(dir)?;
        let cfg = Config {
            models: dir.join("models"),
            music: dir.join("music"),
            ..Config::defaults()?
        };
        let path = cfg.flash();
        for file in [
            ".venv/bin/python",
            "models/lm-int4/model.safetensors",
            "models/dit/weights.safetensors",
            "models/decoder/weights.safetensors",
        ] {
            let file = path.join(file);
            fs::create_dir_all(file.parent().unwrap())?;
            fs::write(&file, "test")?;
            fs::set_permissions(&file, fs::Permissions::from_mode(0o700))?;
        }
        fs::create_dir_all(path.join("bin"))?;
        let bin = path.join("bin/acemusic");
        fs::write(
            &bin,
            r#"#!/usr/bin/python
import http.server,os,sys
from pathlib import Path
mode=Path("mode").read_text() if Path("mode").exists() else "ready"
if mode=="failed":
    logs=Path(sys.argv[sys.argv.index("--out")+1])/"logs"
    logs.mkdir(parents=True)
    (logs/"audio.log").write_text("torch.OutOfMemoryError: CUDA out of memory. Tried to allocate 24.00 MiB.\nRuntimeError: worker unavailable\n")
    (logs/"lm.log").write_text("INFO Final IR op priority after setting platform defaults\n")
    print("RuntimeError: warmup failed",file=sys.stderr,flush=True)
class Server(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        assert self.path == "/api/info"
        self.send_response(200)
        self.end_headers()
        self.wfile.write(('{"readiness":"'+mode+'","model":"flash"}').encode())
port=int(sys.argv[sys.argv.index("--port")+1])
server=http.server.HTTPServer(("127.0.0.1",port),Server)
Path("pid").write_text(str(os.getpid()))
server.serve_forever()
"#,
        )?;
        fs::set_permissions(&bin, fs::Permissions::from_mode(0o700))?;
        lib.set("config", &cfg)?;
        Ok((lib, path))
    }

    #[test]
    fn busy_gpu_blocks_flash_before_spawn_and_releases_lock() -> Result<()> {
        let tmp = tempfile::tempdir()?;
        let (lib, path) = test_flash(tmp.path())?;
        TEST_CUDA_READING.set(Some("Test GPU, 16, 8192"));
        let error = Prepared::new(tmp.path(), "flash", 1, &mut |_, _| Ok(()))
            .err()
            .context("Unexpected Flash startup on a busy GPU")?;
        assert!(memory_failure(&error.to_string()));
        assert!(error.to_string().contains("16 MiB"));
        assert!(!path.join("pid").exists());
        assert_released(&lib)
    }

    #[test]
    fn prepared_worker_starts_restarts_cancels_and_stops_when_idle() -> Result<()> {
        let tmp = tempfile::tempdir()?;
        let (mut lib, path) = test_flash(tmp.path())?;
        let epoch = AtomicU64::new(0);
        let (work, rx) = mpsc::channel();
        let (out, events) = mpsc::channel::<Value>();
        let receive = |state: &str| -> Result<()> {
            let event = events.recv_timeout(Duration::from_secs(12))?;
            ensure!(event["state"] == state, "{state}: {event}");
            Ok(())
        };
        let pid = || -> Result<PathBuf> {
            Ok(Path::new("/proc").join(fs::read_to_string(path.join("pid"))?))
        };
        thread::scope(|s| -> Result<()> {
            let dir = tmp.path();
            let e = &epoch;
            s.spawn(move || {
                TEST_CUDA_READING.set(Some(FREE_GPU));
                serve_until(
                    dir,
                    rx,
                    e,
                    &|value| {
                        let _ = out.send(value);
                    },
                    Duration::from_secs(1),
                )
            });
            let mut send = move |op| -> Result<()> {
                let req = control(&mut lib, op, "flash", None, e)?;
                work.send(req)
                    .map_err(|_| anyhow::anyhow!("queue disconnected"))?;
                Ok(())
            };
            send(Operation::Start)?;
            receive("starting")?;
            receive("ready")?;
            let first = pid()?;
            assert!(first.exists());
            send(Operation::Restart)?;
            receive("starting")?;
            receive("ready")?;
            let second = pid()?;
            assert_ne!(first, second);
            assert!(!first.exists() && second.exists());
            send(Operation::Stop)?;
            receive("idle")?;
            assert!(!second.exists());
            fs::write(path.join("mode"), "loading")?;
            send(Operation::Start)?;
            receive("starting")?;
            send(Operation::Stop)?;
            receive("idle")?;
            fs::write(path.join("mode"), "ready")?;
            send(Operation::Start)?;
            receive("starting")?;
            receive("ready")?;
            let last = pid()?;
            receive("idle")?;
            assert!(!last.exists());
            Ok(())
        })?;
        assert_released(&Library::open(tmp.path())?)
    }

    #[test]
    fn startup_oom_pauses_remaining_takes_and_keeps_the_cause() -> Result<()> {
        TEST_CUDA_READING.set(Some(FREE_GPU));
        let tmp = tempfile::tempdir()?;
        let (mut lib, path) = test_flash(tmp.path())?;
        fs::write(path.join("mode"), "failed")?;
        let ids = lib.enqueue(
            Recipe {
                prompt: "test".into(),
                model: "flash".into(),
                seconds: 30,
                ..Default::default()
            },
            2,
            None,
            &[],
        )?;
        let events = std::cell::RefCell::new(Vec::new());
        assert!(super::super::drain(tmp.path(), &|e| events
            .borrow_mut()
            .push(e))?);
        let first = lib.job(ids[0])?;
        assert_eq!(first.state, "failed");
        assert!(memory_failure(&first.error));
        assert!(!first.error.contains("Final IR"));
        assert_eq!(lib.job(ids[1])?.state, "queued");
        assert_eq!(lib.get::<bool>("paused")?, Some(true));
        assert!(
            events
                .borrow()
                .iter()
                .any(|e| e["event"] == "autoPaused" && e["memory"] == true)
        );
        assert_released(&lib)
    }

    #[test]
    fn detects_nested_memory_errors() {
        assert!(memory_failure(
            "Flash warmup failed • torch.OutOfMemoryError: CUDA out of memory."
        ));
        assert!(!memory_failure("model worker exited"));
    }
    #[test]
    fn restart_is_restricted_to_the_running_local_take() -> Result<()> {
        let dir = tempfile::tempdir()?;
        let mut lib = Library::open(dir.path())?;
        let epoch = AtomicU64::new(0);
        let recipe = Recipe {
            prompt: "test".into(),
            model: "flash".into(),
            seconds: 30,
            ..Default::default()
        };
        let ids = lib.enqueue(recipe, 2, None, &[])?;
        let id = lib.claim()?.unwrap().id;
        lib.progress(id, "loading", 0.17)?;
        assert!(control(&mut lib, Operation::Stop, "flash", Some(ids[1]), &epoch).is_err());
        assert!(control(&mut lib, Operation::Restart, "turbo", Some(id), &epoch).is_err());
        assert!(control(&mut lib, Operation::Start, "lyria", None, &epoch).is_err());
        control(&mut lib, Operation::Restart, "flash", Some(id), &epoch)?;
        lib.failed(id, "Canceled")?;
        assert_eq!(lib.job(id)?.state, "queued");
        assert_eq!(lib.claim()?.unwrap().id, id);
        assert_eq!(lib.job(id)?.progress, 0.);
        control(&mut lib, Operation::Stop, "flash", Some(id), &epoch)?;
        assert_eq!(lib.job(id)?.state, "canceling");
        lib.failed(id, "Canceled")?;
        assert!(lib.claim()?.is_none());
        Ok(())
    }
}
