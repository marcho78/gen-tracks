use crate::{
    audio,
    config::Config,
    domain::{Job, Metadata, Track, now},
    flash::Flash,
    jobs::Claim,
    library::Library,
    local::RenderLock,
    step::Step,
};
pub mod runtime;
use anyhow::{Context, Result, ensure};
use serde_json::{Value, json};
use std::{
    fs,
    path::Path,
    time::{Duration, Instant},
};

pub type Report<'a> = dyn FnMut(&str, f32) -> Result<()> + 'a;
pub type Notify<'a> = dyn Fn(Value) + 'a;

enum Driver {
    Cloud,
    SingleTake(Option<crate::local::Helper>),
    Flash(Box<Flash>),
    Step(Step),
}

struct Session {
    identity: (std::path::PathBuf, String, bool),
    driver: Driver,
}

fn render(
    session: &mut Option<Session>,
    lib: &Library,
    config: &Config,
    job: &Job,
    report: &mut Report<'_>,
    preview: &dyn Fn(&Path, f64),
) -> Result<Track> {
    let r = &job.recipe;
    let number = job.number;
    let dir = &lib.dir;
    let temp = tempfile::Builder::new().prefix(".audio-").tempdir_in(dir)?;
    let output = temp.path().join("render.flac");
    if r.model == crate::dj::MIX {
        *session = None;
        return crate::dj::render(lib, config, job, &output, report);
    }
    let rework = if let (Some(change), Some(id)) = (&r.change, r.parent) {
        let track = lib.track(id)?;
        let current = audio::inspect(&track.path)?;
        ensure!(
            current.bytes == track.bytes && (current.duration - track.duration).abs() < 0.01,
            "Source audio changed. Import the recording again."
        );
        let window = change.window(track.duration, &r.model)?;
        Some((track, window))
    } else {
        None
    };
    let identity = (config.models.clone(), r.model.clone(), r.tuning().thinking);
    // Never load the new checkpoint until the old process has released VRAM.
    if !session.as_ref().is_some_and(|s| s.identity == identity) {
        *session = None;
        report("loading", 0.01)?;
        // Turning off a model applies to new submissions. Honor work already queued.
        config.available(&r.model)?;
        let driver = if crate::cloud::model(&r.model).is_some() {
            Driver::Cloud
        } else if crate::models::single_take(&r.model) {
            Driver::SingleTake(None)
        } else if r.model == "flash" {
            Driver::Flash(Box::new(Flash::launch(config, dir, report)?))
        } else {
            Driver::Step(Step::launch(config, r, dir)?)
        };
        *session = Some(Session { identity, driver });
    }
    report("", 0.0)?;
    // Splice the rendered section into the source only after the worker succeeds.
    let (target, region) = if let Some((track, window)) = &rework {
        report("reference", 0.06)?;
        (
            crate::rework::Window::rendered(&output),
            Some(window.prepare(
                &track.path,
                &output,
                crate::models::is_stable_audio(&r.model),
            )?),
        )
    } else {
        (output.clone(), None)
    };
    let metadata = match &mut session.as_mut().unwrap().driver {
        Driver::Cloud => crate::cloud::generate(lib, job, &output, report)?,
        Driver::SingleTake(ready) => {
            let helper = match ready.take() {
                Some(helper) => helper,
                None => crate::models::music::start(lib, config, &r.model)?,
            };
            crate::models::music::render(helper, r, &target, region, report)?
        }
        Driver::Flash(model) => model.render(r, &output, report, preview)?,
        Driver::Step(model) => model.render(r, &target, region, report)?,
    };
    if let Some((track, window)) = &rework {
        report("encoding", 0.95)?;
        window.splice(track, &output)?;
    }
    report("encoding", 0.96)?;
    let mut track = audio::inspect(&output)?;
    let title = r.display_title();
    let mut bpm = r.bpm;
    if bpm == 0 {
        bpm = metadata["bpm"].as_f64().map_or(0, |n| n.round() as u16);
    }
    let key = if r.key.is_empty() {
        metadata["keyscale"].as_str().unwrap_or_default().to_owned()
    } else {
        r.key.clone()
    };
    let cover = ((u32::from(audio::cover_for(&r.genre, &title)) + number - 1) % 16) as u8;
    track.meta = Metadata {
        title,
        bpm,
        key,
        cover,
        genre: r.genre.clone(),
        album: r.album.clone(),
        ..Default::default()
    };
    if let Some((parent, _)) = rework {
        track.meta.artist = parent.meta.artist;
        track.meta.album = parent.meta.album;
        track.meta.tags = parent.meta.tags;
        track.meta.cover = parent.meta.cover;
        track.meta.artwork = parent.meta.artwork;
    }
    track.source = "generated".into();
    if job.dj_set
        && let Some(set) = lib.set_name(job.batch)?
    {
        track.meta.album = set;
    }
    track.recipe = r.clone();
    track.added = now();
    track.wave = audio::waveform(&track)?;
    report("saving", 0.99)?;
    // Publication is atomic. A cancel arriving during this last copy cannot
    // discard an already finished song.
    audio::publish(track, &config.music, r.seed.map_or(job.id, i64::from), dir)
}

fn run_one(
    lib: &Library,
    session: &mut Option<Session>,
    job: &Job,
    notify: &Notify<'_>,
) -> Result<Track> {
    let config = lib.config()?;
    fs::create_dir_all(&config.music)
        .with_context(|| format!("Cannot create {}", config.music.display()))?;
    let mut last_activity = Instant::now();
    let bundled = crate::models::bundled(&job.recipe.model);
    let mut last = (String::new(), -1.0);
    let mut report = |stage: &str, p: f32| -> Result<()> {
        ensure!(
            last_activity.elapsed() < Duration::from_secs(7200),
            "Model timed out after two hours{}.",
            if bundled { " without progress" } else { "" }
        );
        if !stage.is_empty() && (stage != last.0 || p > last.1 + 0.003) {
            if bundled && p > last.1 {
                last_activity = Instant::now();
            }
            let value = p.max(last.1);
            ensure!(lib.progress(job.id, stage, value)?, "Canceled");
            notify(json!({"event":"progress","id":job.id,"stage":stage,"progress":value}));
            last = (stage.to_owned(), value);
        } else {
            ensure!(lib.running(job.id)?, "Canceled");
        }
        Ok(())
    };
    render(
        session,
        lib,
        &config,
        job,
        &mut report,
        &|path, duration| {
            notify(json!({"event":"preview","id":job.id,"path":path,"duration":duration}))
        },
    )
}

// All processes sharing the same library use a single exclusive render lock.
// Queuing, metadata edits and playback do not wait on that lock.
pub fn drain(dir: &Path, notify: &Notify<'_>) -> Result<bool> {
    drain_ready(dir, notify, None)
}
fn drain_ready(
    dir: &Path,
    notify: &Notify<'_>,
    ready: Option<(Session, RenderLock)>,
) -> Result<bool> {
    // Drop the session before releasing the lock, including on error.
    let (lock, mut session) = if let Some((session, lock)) = ready {
        (lock, Some(session))
    } else {
        let Some(lock) = RenderLock::try_acquire(dir)? else {
            return Ok(false);
        };
        (lock, None)
    };
    // Wake other windows only after committed changes. Their file watches
    // never need the prompt, the output path or any other private payload.
    let notify: &Notify<'_> = &|event| {
        lock.notify_observers();
        notify(event);
    };
    let mut lib = Library::open(dir)?;
    if lib.recover_jobs()? > 0 {
        notify(json!({"event":"queue"}));
    }
    let mut failures = 0;
    loop {
        let prepared = session.as_ref().and_then(|s| match &s.driver {
            Driver::Cloud | Driver::SingleTake(None) => None,
            _ => Some(s.identity.1.as_str()),
        });
        let job = match lib.claim_next(crate::process::memory::render_room(), prepared)? {
            Claim::Release => {
                session = None;
                crate::models::gguf::rescan();
                continue;
            }
            Claim::LowMemory => {
                notify(json!({"event":"queue"}));
                notify(json!({"event":"autoPaused","systemMemory":true}));
                break;
            }
            Claim::Idle => {
                // Unload the music session before drawing, and check for new
                // audio between covers.
                session = None;
                if crate::pictures::next(&mut lib, notify)? {
                    continue;
                }
                break;
            }
            Claim::Started(id) => lib.job(id)?,
        };
        notify(json!({"event":"queue","started":job.id}));
        match run_one(&lib, &mut session, &job, notify) {
            Ok(track) => {
                let id = lib.finish_track(job.id, &track)?;
                notify(
                    json!({"event":"rendered","track":id,"job":job.id,"title":track.meta.title}),
                );
                failures = 0;
            }
            Err(e) => {
                if e.is::<crate::process::DeviceBlocked>() && lib.pause_blocked(job.id)? {
                    notify(json!({"event":"queue","ended":job.id}));
                    notify(
                        json!({"event":"deviceBlocked","model":job.recipe.model,"message":e.to_string()}),
                    );
                    break;
                }
                let was_running = lib.running(job.id)?;
                let message = format!("{e:#}");
                lib.failed(job.id, &message.chars().take(2500).collect::<String>())?;
                if was_running {
                    failures += 1;
                    let memory = runtime::memory_failure(&message);
                    let system_memory = message.contains("Not enough system memory")
                        || message.contains("App memory limit");
                    if (memory || failures >= 2) && lib.jobs()?.iter().any(|j| j.state == "queued")
                    {
                        lib.set("paused", &true)?;
                        notify(
                            json!({"event":"autoPaused","memory":memory,"systemMemory":system_memory}),
                        );
                    }
                    notify(
                        json!({"event":"jobFailed","job":job.id,"model":job.recipe.model,"memory":memory,"systemMemory":system_memory}),
                    );
                }
                notify(json!({"event":"queue","ended":job.id}));
                session = None;
            }
        }
        crate::session::notify_if_finished(&lib, job.batch);
    }
    drop(session);
    Ok(true)
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::domain::Recipe;

    #[test]
    fn reopening_follows_a_live_render_and_pauses_after_an_interruption() -> Result<()> {
        let dir = tempfile::tempdir()?;
        let mut lib = Library::open(dir.path())?;
        let ids = lib.enqueue(
            Recipe {
                prompt: "Soft strings".into(),
                ..Recipe::default()
            },
            2,
            None,
            &[],
        )?;
        let lock = crate::local::gpu_lock(&lib)?.context("test render lock")?;
        lib.claim()?.context("test take")?;
        use crate::jobs::Reopened;
        assert_eq!(lib.reopen_queue()?, Reopened::Following);
        assert!(lib.running(ids[0])?);
        assert_ne!(lib.get::<bool>("paused")?, Some(true));
        drop(lock);
        assert_eq!(lib.reopen_queue()?, Reopened::Paused);
        assert_eq!(lib.reopen_queue()?, Reopened::Idle);
        assert_eq!(lib.get::<bool>("paused")?, Some(true));
        assert_eq!(lib.job(ids[0])?.state, "failed");
        assert_eq!(lib.job(ids[1])?.state, "queued");
        assert_eq!(lib.job(ids[1])?.started, 0);
        Ok(())
    }

    #[test]
    #[ignore = "Uses the installed ACE checkpoints and CUDA GPU"]
    fn local_render() -> Result<()> {
        let tmp = tempfile::tempdir()?;
        let mut cfg = Config::defaults()?;
        cfg.music = tmp.path().join("audio");
        let mut lib = Library::open(tmp.path())?;
        lib.set("config", &cfg)?;
        let playlist = lib.playlist(None, "Render test", &[])?;
        let models =
            std::env::var("GT_TEST_MODELS").unwrap_or("turbo,flash,xl-sft,sft,xl-turbo".into());
        let mut expected = 0;
        for model in models.split(',') {
            let count = if model == "turbo" { 2 } else { 1 };
            let r=Recipe{model:model.into(),title:"Dawn Studies".into(),seconds:16,
                genre:"Ambient".into(),prompt:"Original instrumental soundscape with soft felt piano, delicate wooden chimes, and slowly opening warm analog pads, 80 BPM".into(),
                bpm:80,seed:Some(142),..Default::default()};
            cfg.check(model)?;
            lib.enqueue(r, count, Some(playlist), &[])?;
            expected += count;
        }
        let start = Instant::now();
        drain(tmp.path(), &|e| {
            eprintln!("{:.2}s {e}", start.elapsed().as_secs_f64())
        })?;
        let mut previous = 0;
        let mut jobs = lib.jobs()?;
        jobs.sort_by_key(|j| j.id);
        for j in &jobs {
            eprintln!(
                "{} #{} {} {} {} ms",
                j.recipe.model,
                j.number,
                j.state,
                j.error,
                j.finished - j.started
            );
            if let Some(t) = j.track {
                let track = lib.track(t)?;
                eprintln!(
                    "{} {}s {}Hz {}ch {} bytes",
                    track.path.display(),
                    track.duration,
                    track.sample_rate,
                    track.channels,
                    track.bytes
                );
                assert!(track.duration > 2.0 && track.wave.bytes().any(|b| b > 52));
                assert!(j.started >= previous);
                previous = j.finished;
                assert_eq!(track.recipe.seed, j.recipe.seed);
            }
        }
        assert_eq!(lib.playlists()?[0].members.len(), expected as usize);
        assert_eq!(lib.tracks()?.len(), expected as usize);
        Ok(())
    }
}
