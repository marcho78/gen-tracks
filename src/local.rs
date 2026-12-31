//! Cancellable, short-lived helpers in the installed local Python runtime.
//! The model directory, script and result files are always chosen by Rust.
use crate::{
    engine::Report,
    library::Library,
    process::{Worker, memory::Profile},
};
use anyhow::{Context, Result, bail, ensure};
use serde::Deserialize;
use serde_json::{Value, json};
use std::{
    fs::File,
    io::{BufRead, BufReader, Write},
    process::{Command, Stdio},
    sync::mpsc::{self, RecvTimeoutError},
    thread,
    time::{Duration, Instant},
};

#[derive(Debug, Deserialize)]
#[serde(tag = "kind", rename_all = "camelCase")]
pub enum Task {
    Podcast {
        request: Box<crate::podcast::Task>,
    },
    Cover {
        request: crate::pictures::Request,
    },
    Stems {
        id: i64,
        count: u8,
    },
    Router {
        request: crate::cloud::router::Writing,
    },
    Enhance {
        request: Box<crate::assist::enhance::Request>,
    },
    PlanBatch {
        request: Box<crate::batch::Request>,
    },
    Titles {
        sources: Vec<crate::titles::Source>,
        #[serde(default)]
        writer: String,
        #[serde(default)]
        remote: String,
        #[serde(default)]
        allow_cloud: bool,
    },
    SetWriter {
        brief: Box<crate::dj::Brief>,
        model: String,
        allow_cloud: bool,
    },
    Writing {
        prompt: String,
        lyrics: String,
        language: String,
        draft: bool,
        large: bool,
    },
    Suggest {
        id: i64,
        large: bool,
    },
}

impl Task {
    pub fn execute(
        &self,
        lib: &Library,
        token: u64,
        report: &mut Report<'_>,
        preview: &mut Option<crate::edit::Preview>,
    ) -> Result<Value> {
        match self {
            Self::Podcast { request } => {
                crate::podcast::execute(lib, request, token, report, preview)
            }
            Self::Cover { request } => crate::pictures::generate(lib, request, report),
            Self::Router { request } => crate::cloud::router::write(lib, request, report),
            Self::Enhance { request } => request.run(lib, report),
            Self::PlanBatch { request } => request.preview(lib, report),
            Self::Titles {
                sources,
                writer,
                remote,
                allow_cloud,
            } => crate::titles::suggestions(lib, sources, writer, remote, *allow_cloud, report),
            Self::SetWriter {
                brief,
                model,
                allow_cloud,
            } => crate::cloud::router::arrange(
                lib,
                lib.plan_set((**brief).clone())?,
                model,
                *allow_cloud,
                report,
            ),
            Self::Writing {
                prompt,
                lyrics,
                language,
                draft,
                large,
            } => crate::assist::write(lib, prompt, lyrics, language, *draft, *large, report),
            Self::Suggest { id, large } => crate::assist::tags(lib, *id, *large, report),
            Self::Stems { id, count } => {
                *preview = None;
                let result = crate::stems::prepare(lib, *id, *count, token, report)?;
                let value = json!({"tracks":result.parts});
                *preview = Some(result);
                Ok(value)
            }
        }
    }
}

/// Exclusive ownership of a library's renderer, including prepared workers.
pub(crate) struct RenderLock(File);

impl RenderLock {
    pub(crate) fn try_acquire(dir: &std::path::Path) -> Result<Option<Self>> {
        let file = File::options()
            .read(true)
            .write(true)
            .create(true)
            .truncate(false)
            .open(dir.join("render.lock"))?;
        match file.try_lock() {
            Ok(()) => Ok(Some(Self(file))),
            Err(std::fs::TryLockError::WouldBlock) => Ok(None),
            Err(std::fs::TryLockError::Error(e)) => Err(e.into()),
        }
    }

    pub(crate) fn notify_observers(&self) {
        let _ = self.0.set_modified(std::time::SystemTime::now());
    }
}

impl Drop for RenderLock {
    fn drop(&mut self) {
        // A concurrent fork can keep a copy of the descriptor until exec.
        // Release ownership and wake watchers even if final close is delayed.
        let _ = self.0.unlock();
        self.notify_observers();
    }
}

pub(crate) fn gpu_lock(lib: &Library) -> Result<Option<RenderLock>> {
    RenderLock::try_acquire(&lib.dir)
}

pub fn run(
    lib: &Library,
    project: &std::path::Path,
    model: Profile,
    code: &str,
    request: Value,
    report: &mut Report<'_>,
) -> Result<Value> {
    let python = project.join(".venv/bin/python");
    ensure!(
        crate::config::is_executable(&python),
        "Install the ACE-Step Python runtime and check the Models folder."
    );
    report("loading", 0.01)?;
    script(
        &lib.dir,
        project,
        &python,
        Some(model),
        code,
        request,
        &mut |v| forward(v, report),
    )
}

pub fn forward(v: &Value, report: &mut Report<'_>) -> Result<()> {
    report(
        v["stage"].as_str().unwrap_or(""),
        v["progress"]
            .as_f64()
            .or_else(|| v["fraction"].as_f64())
            .unwrap_or(0.) as f32,
    )
}

/// Run one isolated job, including cancellation checks while the child is silent.
pub fn script(
    data: &std::path::Path,
    project: &std::path::Path,
    python: &std::path::Path,
    model: Option<Profile>,
    code: &str,
    request: Value,
    update: &mut dyn FnMut(&Value) -> Result<()>,
) -> Result<Value> {
    Helper::start(data, project, python, model, code, None)?.finish(request, update)
}

/// A single job can optionally prepare its runtime before receiving a take.
pub struct Helper {
    worker: Worker,
    rx: mpsc::Receiver<Value>,
}
impl Helper {
    pub fn start(
        data: &std::path::Path,
        project: &std::path::Path,
        python: &std::path::Path,
        model: Option<Profile>,
        code: &str,
        options: Option<Value>,
    ) -> Result<Self> {
        let root = tempfile::Builder::new()
            .prefix(".helper-")
            .tempdir_in(data)?;
        let script = root.path().join("process.py");
        std::fs::write(&script, code)?;
        let mut cmd = if model.is_some() {
            Worker::model_command(python)
        } else {
            Command::new(python)
        };
        cmd.current_dir(project)
            .args(["-I", "-B", "-u"])
            .arg(script)
            .args(options.map(|v| v.to_string()))
            .stdin(Stdio::piped())
            .stdout(Stdio::piped());
        let mut worker = Worker::spawn(cmd, root, model)?;
        let pipe = worker
            .stdout
            .take()
            .context("Missing local progress channel.")?;
        let (tx, rx) = mpsc::channel();
        thread::spawn(move || {
            for line in BufReader::new(pipe).lines().map_while(Result::ok) {
                if let Some(v) = line.strip_prefix("GT:")
                    && let Ok(event) = serde_json::from_str::<Value>(v)
                    && tx.send(event).is_err()
                {
                    break;
                }
            }
        });
        Ok(Self { worker, rx })
    }
    pub fn check(&self) -> Result<()> {
        self.worker.check()
    }
    pub fn prepare(&mut self, report: &mut Report<'_>) -> Result<()> {
        let input = self
            .worker
            .stdin
            .as_mut()
            .context("Missing helper input.")?;
        writeln!(input, "{}", json!({"prepare":true}))?;
        input.flush()?;
        loop {
            self.worker.check_memory()?;
            match self.rx.recv_timeout(Duration::from_millis(200)) {
                Ok(v) if v["ready"] == true => return Ok(()),
                Ok(v) if v["error"].is_string() => bail!("{}", v["error"]),
                Ok(v) => forward(&v, report)?,
                Err(RecvTimeoutError::Timeout) => {
                    report("", 0.)?;
                    self.worker.check()?;
                }
                Err(RecvTimeoutError::Disconnected) => {
                    bail!("The local music engine stopped. {}", self.worker.reason())
                }
            }
        }
    }
    pub fn finish(
        self,
        request: Value,
        update: &mut dyn FnMut(&Value) -> Result<()>,
    ) -> Result<Value> {
        self.finish_render(request, false, update)
    }
    pub fn finish_render(
        self,
        request: Value,
        allow_long_render: bool,
        update: &mut dyn FnMut(&Value) -> Result<()>,
    ) -> Result<Value> {
        let Self { mut worker, rx } = self;
        writeln!(
            worker.stdin.take().context("Missing helper input.")?,
            "{request}"
        )?;
        let mut last_activity = Instant::now();
        let mut high_water = 0.;
        let mut done = None;
        loop {
            worker.check_memory()?;
            ensure!(
                last_activity.elapsed() < Duration::from_secs(14400),
                "Local processing timed out."
            );
            match rx.recv_timeout(Duration::from_millis(200)) {
                Ok(v) => {
                    if allow_long_render
                        && let Some(p) = v["progress"].as_f64()
                        && p > high_water
                    {
                        high_water = p;
                        last_activity = Instant::now();
                    }
                    if let Some(error) = v["error"].as_str() {
                        bail!("{error}")
                    }
                    if v["done"] == true {
                        done = Some(v["value"].clone());
                    } else {
                        update(&v)?;
                    }
                }
                Err(RecvTimeoutError::Timeout) => update(&Value::Null)?,
                Err(RecvTimeoutError::Disconnected) => {
                    let Some(status) = worker.exited()? else {
                        update(&Value::Null)?;
                        thread::sleep(Duration::from_millis(30));
                        continue;
                    };
                    if status.exit_status() == Some(0)
                        && let Some(output) = done
                    {
                        return Ok(output);
                    }
                    bail!("Local processing stopped. {}", worker.reason())
                }
            }
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn render_lock_releases_even_with_an_inherited_descriptor() -> Result<()> {
        let tmp = tempfile::tempdir()?;
        let acquire = || RenderLock::try_acquire(tmp.path());
        let owner = acquire()?.context("first renderer")?;
        // A duplicate shares the same open file description as a forked copy.
        let inherited = owner.0.try_clone()?;
        assert!(acquire()?.is_none());
        drop(owner);
        let next = acquire()?.context("next renderer")?;
        drop(inherited);
        assert!(acquire()?.is_none());
        drop(next);
        assert!(acquire()?.is_some());
        Ok(())
    }

    #[test]
    fn cancel_a_stalled_install_before_it_can_publish() -> Result<()> {
        let tmp = tempfile::tempdir()?;
        let code = r#"import signal
print('GT:{"stage":"build"}',flush=True)
signal.pause()
"#;
        let mut started = false;
        let result = script(
            tmp.path(),
            tmp.path(),
            std::path::Path::new("python3"),
            None,
            code,
            json!({}),
            &mut |e| {
                if e["stage"] == "build" {
                    started = true;
                }
                if started && e.is_null() {
                    bail!("Canceled")
                }
                Ok(())
            },
        );
        assert!(started);
        assert_eq!(result.unwrap_err().to_string(), "Canceled");
        assert_eq!(std::fs::read_dir(tmp.path())?.count(), 0);
        Ok(())
    }
}
