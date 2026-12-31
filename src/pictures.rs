//! The shared renderer for the cover editor, automatic artwork and the CLI.
//! The embedded renderer lives for one image. It uses the same exclusive GPU lock as audio.
use crate::{
    artwork,
    domain::{Track, now, random_seed},
    engine::Report,
    library::Library,
    models,
    process::{Worker, memory::Profile},
};
use anyhow::{Context, Result, bail, ensure};
use rusqlite::{OptionalExtension, params};
use serde::{Deserialize, Serialize};
use serde_json::{Value, json};
use std::{
    fs::{self, File},
    io::{Read, Seek, SeekFrom},
    os::unix::fs::DirBuilderExt,
    path::Path,
    process::{Command, Stdio},
    thread,
    time::{Duration, Instant},
};

#[derive(Clone, Debug, Deserialize, Serialize, PartialEq)]
#[serde(default)]
pub struct Preferences {
    pub model: String,
    pub automatic: bool,
}
impl Default for Preferences {
    fn default() -> Self {
        Self {
            model: "flux".into(),
            automatic: false,
        }
    }
}

#[derive(Debug, Deserialize)]
pub struct Request {
    pub model: Option<String>,
    pub prompt: String,
    pub seed: Option<u32>,
}

impl Library {
    pub fn artwork_preferences(&self) -> Result<Preferences> {
        Ok(self.get("cover.defaults")?.unwrap_or_default())
    }

    pub fn set_artwork_preferences(&self, prefs: &Preferences) -> Result<()> {
        ensure!(models::is_artwork(&prefs.model), "Choose an artwork model.");
        if prefs.automatic {
            self.config()?.check(&prefs.model)?;
        }
        let tx = self.db.unchecked_transaction()?;
        self.set("cover.defaults", prefs)?;
        if !prefs.automatic {
            self.cancel_covers(None)?;
        }
        tx.commit()?;
        Ok(())
    }

    pub fn saved_cover(&self, id: &str) -> Result<Option<Value>> {
        if id.is_empty() {
            return Ok(None);
        }
        artwork::file(&self.dir, id)?;
        self.get(&format!("cover.image.{id}"))
    }

    pub fn cover_queue(&self) -> Result<Value> {
        Ok(self.db.query_row("SELECT track,model,stage,progress,(SELECT count(*) FROM cover_queue)
             FROM cover_queue ORDER BY track LIMIT 1", [], |r| Ok(json!({
                "track":r.get::<_,i64>(0)?, "model":r.get::<_,String>(1)?,
                "stage":r.get::<_,String>(2)?, "progress":r.get::<_,f64>(3)?, "count":r.get::<_,i64>(4)?
            }))).optional()?.unwrap_or(Value::Null))
    }

    pub fn cancel_covers(&self, track: Option<i64>) -> Result<()> {
        self.db.execute(
            "DELETE FROM cover_queue WHERE ?1 IS NULL OR track=?1",
            [track],
        )?;
        Ok(())
    }
}

// Called only from the audio worker while it holds render.lock. The queue
// entry doubles as a cancellation token, including across app instances.
pub fn next(lib: &mut Library, notify: &crate::engine::Notify<'_>) -> Result<bool> {
    if lib.get::<bool>("paused")? == Some(true) {
        return Ok(false);
    }
    let entry = lib
        .db
        .query_row(
            "SELECT track,model FROM cover_queue ORDER BY track LIMIT 1",
            [],
            |row| Ok((row.get::<_, i64>(0)?, row.get::<_, String>(1)?)),
        )
        .optional()?;
    let Some((track, model)) = entry else {
        return Ok(false);
    };
    if crate::process::memory::check_start(&model).is_err() {
        lib.set("paused", &true)?;
        notify(json!({"event":"queue"}));
        notify(json!({"event":"autoPaused","systemMemory":true}));
        return Ok(false);
    }
    let rendered = lib.track(track).and_then(|t| {
        ensure!(
            t.meta.artwork.is_empty() && !t.meta.trashed,
            "Cover changed."
        );
        let request = Request {
            model: Some(model.clone()),
            prompt: track_prompt(&t),
            seed: t.recipe.seed,
        };
        draw(lib, &request, &mut |stage, fraction| {
            if stage.is_empty() {
                let active: bool = lib.db.query_row(
                    "SELECT EXISTS(SELECT 1 FROM cover_queue WHERE track=?1)",
                    [track],
                    |row| row.get(0),
                )?;
                ensure!(active, "Canceled");
            } else {
                ensure!(
                    lib.db.execute(
                        "UPDATE cover_queue SET stage=?1,progress=?2 WHERE track=?3",
                        params![stage, fraction, track]
                    )? == 1,
                    "Canceled"
                );
                notify(json!({"event":"queue"}));
            }
            Ok(())
        })
    });
    finish(lib, track, &model, rendered, notify)?;
    Ok(true)
}

fn finish(
    lib: &mut Library,
    track: i64,
    model: &str,
    rendered: Result<Value>,
    notify: &crate::engine::Notify<'_>,
) -> Result<()> {
    let tx = lib
        .db
        .transaction_with_behavior(rusqlite::TransactionBehavior::Immediate)?;
    if let Err(error) = &rendered
        && error.is::<crate::process::DeviceBlocked>()
        && tx.execute(
            "UPDATE cover_queue SET stage='queued',progress=0 WHERE track=?1",
            [track],
        )? == 1
    {
        tx.execute(
            "INSERT INTO settings(key,value) VALUES('paused','true')
             ON CONFLICT(key) DO UPDATE SET value='true'",
            [],
        )?;
        tx.commit()?;
        notify(json!({"event":"queue"}));
        notify(json!({"event":"deviceBlocked","model":model,"message":error.to_string()}));
        return Ok(());
    }
    // Preserve every intervening metadata edit. A user-supplied cover or a
    // cancellation always wins, including while the PNG is being saved.
    if let Ok(value) = &rendered {
        tx.execute("UPDATE tracks SET document=json_set(document,'$.meta.artwork',?1)
            WHERE id=?2 AND coalesce(json_extract(document,'$.meta.artwork'),'')=''
            AND NOT coalesce(json_extract(document,'$.meta.trashed'),0)
            AND EXISTS(SELECT 1 FROM cover_queue WHERE track=?2 AND cover=json_extract(document,'$.meta.cover'))",
            params![value["id"].as_str(),track])?;
    }
    let active = tx.execute("DELETE FROM cover_queue WHERE track=?1", [track])? > 0;
    tx.commit()?;
    let recovered = active && rendered.as_ref().is_ok_and(|v| v["recovered"] == true);
    let error = rendered.err().filter(|_| active).map(|e| format!("{e:#}"));
    notify(
        json!({"event":"coverFinished","track":track,"model":model,"error":error,"recovered":recovered}),
    );
    Ok(())
}

pub fn suggestion(title: &str, genre: &str, music: &str) -> String {
    let subject = [genre, title, music]
        .into_iter()
        .map(|s| s.trim().trim_end_matches('.'))
        .filter(|s| !s.is_empty())
        .collect::<Vec<_>>()
        .join(". ");
    let mut mood: String = subject.chars().take(760).collect();
    if !mood.is_empty() && !mood.ends_with(['.', '!', '?', '。', '！', '？']) {
        mood.push('.');
    }
    format!(
        "Square album cover. {mood} Cinematic lighting, rich colors and a bold silhouette that reads at thumbnail size. Full bleed, no lettering, logos or frames."
    )
}

pub fn track_prompt(t: &Track) -> String {
    suggestion(&t.meta.title, &t.meta.genre, &t.recipe.prompt)
}

/// Reject blank, oversized and truncated requests before starting a model.
/// The prompt is written to a private file instead of the process command line.
fn validate(model: &str, prompt: &str) -> Result<()> {
    ensure!(
        models::is_artwork(model),
        "Choose FLUX or Qwen-Image for artwork."
    );
    ensure!(
        !prompt.trim().is_empty() && prompt.chars().count() <= 2000 && !prompt.contains('\0'),
        "Describe the cover in 1 to 2,000 characters."
    );
    Ok(())
}

fn budget(free_mib: Option<u32>) -> Result<String> {
    match free_mib {
        Some(free) => {
            ensure!(
                free >= 3072,
                "Free at least 3 GiB of GPU memory before generating a cover."
            );
            Ok(format!("{:.1}", ((free - 1024) * 10 / 1024) as f64 / 10.))
        }
        None => Ok("-1".into()), // Reserve 1 GiB using sd.cpp's device measurement.
    }
}

// Only use sampling bars with the requested denominator. Weight loading and
// tiled decoding print unrelated counters in the same stream.
fn progress(log: &str, steps: u32) -> (&'static str, f32) {
    let Some((_, sampling)) = log.rsplit_once("sampling started:") else {
        return ("artLoading", 0.04);
    };
    if sampling.contains("sampling completed") || sampling.contains("vae_decode") {
        return ("artDecoding", 0.93);
    }
    let count = sampling
        .split(['\r', '\n'])
        .rev()
        .find_map(|line| {
            let (_, rest) = line.rsplit_once('|')?;
            let (done, total) = rest.split_whitespace().next()?.split_once('/')?;
            let done: u32 = done.parse().ok()?;
            (total.parse::<u32>().ok()? == steps && done <= steps).then_some(done)
        })
        .unwrap_or(0);
    if count == steps {
        ("artDecoding", 0.93)
    } else {
        ("artDrawing", 0.13 + 0.78 * count as f32 / steps as f32)
    }
}

pub fn generate(lib: &Library, request: &Request, report: &mut Report<'_>) -> Result<Value> {
    let _lock = crate::local::gpu_lock(lib)?
        .context("Another render is using the GPU. Try again when it finishes.")?;
    draw(lib, request, report)
}

pub fn steps(model: &str) -> u32 {
    if model == "flux" { 4 } else { 20 }
}

fn draw(lib: &Library, request: &Request, report: &mut Report<'_>) -> Result<Value> {
    let prefs = lib.artwork_preferences()?;
    let model = request.model.as_deref().unwrap_or(&prefs.model);
    let prompt = request.prompt.trim();
    validate(model, prompt)?;
    let seed = match request.seed {
        Some(n) => n,
        None => random_seed()?,
    };
    let cfg = lib.config()?;
    cfg.check(model)?;
    report("artLoading", 0.01)?;
    let managed = cfg.managed(model);
    let device = models::gguf::device(&cfg, model, true)?;
    models::verify_images(model, &managed, report)?;
    let [diffusion, encoder, decoder] = models::image_weights(model, &managed)?;
    let flux = model == "flux";
    let steps = steps(model);
    let started = Instant::now();
    let work = tempfile::Builder::new()
        .prefix(".helper-")
        .tempdir_in(&lib.dir)?;
    let image = work.path().join("cover.png");
    let text = work.path().join("prompt.txt");
    fs::write(&text, prompt)?;
    let mut cmd = Worker::model_command(std::env::current_exe()?);
    let cpu = device.backend == "CPU";
    if cpu {
        cmd.env("GGML_DISABLE_VULKAN", "1");
    }
    cmd.current_dir(work.path())
        .stdin(Stdio::null())
        .args(["--gguf-worker", "--cover", model, &device.id])
        .arg(budget((!cpu).then_some((device.free >> 20) as u32))?)
        .arg(diffusion)
        .arg(encoder)
        .arg(decoder)
        .arg(steps.to_string())
        .arg(seed.to_string());
    let profile = Profile::new(model)
        .with_device(&device)
        .with_encoder(if flux { "Qwen3-4B" } else { "Qwen2.5-VL-7B" });
    report("", 0.)?;
    let worker = Worker::logged(cmd, work, profile)?;
    let mut last = 0.;
    let recovered = loop {
        if let Some(status) = worker.exited()? {
            if status.exit_status() == Some(0) {
                break false;
            }
            // Some Vulkan driver versions can fault in exit() after the
            // engine has closed the output. Never recover a cancellation,
            // an unfinished render, a missing file or a failed image write.
            if saved_before_exit(status.terminating_signal(), &worker.log_tail()) {
                break true;
            }
            bail!(
                "Artwork generation stopped ({}). {}",
                status.terminating_signal().map_or_else(
                    || format!("exit {}", status.exit_status().unwrap_or(-1)),
                    |sig| format!("signal {sig}")
                ),
                worker.reason()
            );
        }
        ensure!(
            started.elapsed() < Duration::from_secs(3600),
            "Artwork generation timed out."
        );
        let (stage, fraction) = progress(&worker.log_tail(), steps);
        if fraction > last {
            report(stage, fraction)?;
            last = fraction;
        } else {
            report("", 0.)?;
        }
        thread::sleep(Duration::from_millis(180));
    };
    report("saving", 0.97)?;
    let mut input = File::open(&image).context("The image model did not produce a PNG.")?;
    validate_png(&mut input)?;
    if recovered {
        verify_recovery(&image)?;
    }
    let id = artwork::cache(&lib.dir, &image, None)?;
    report("", 0.)?;
    let path = publish(&cfg.music, model, seed, &mut input)?;
    let value = json!({"id":id,"model":model,"prompt":prompt,"seed":seed,"steps":steps,
        "width":1024,"height":1024,"device":device,"path":path,"seconds":started.elapsed().as_secs_f64(),"recovered":recovered});
    lib.set(&format!("cover.image.{id}"), &value)?;
    Ok(value)
}

fn saved_before_exit(signal: Option<i32>, log: &str) -> bool {
    signal == Some(libc::SIGSEGV)
        && log.lines().next_back() == Some("Gen Tracks saved cover.png successfully.")
}

fn verify_recovery(path: &Path) -> Result<()> {
    // Decode the full-size frame with strict CRC and bitstream checks before
    // making either the original or its library thumbnail available.
    let result = Command::new("ffmpeg")
        .args([
            "-nostdin",
            "-v",
            "error",
            "-xerror",
            "-err_detect",
            "crccheck+bitstream+explode",
            "-protocol_whitelist",
            "file",
            "-max_pixels",
            "1048576",
            "-c:v",
            "png",
            "-i",
        ])
        .arg(path)
        .args(["-map", "0:v:0", "-f", "null", "-"])
        .output()?;
    ensure!(
        result.status.success() && result.stderr.is_empty(),
        "The renderer stopped and its output failed image verification."
    );
    Ok(())
}

fn validate_png(input: &mut File) -> Result<()> {
    let mut header = [0; 24];
    input.read_exact(&mut header)?;
    let mut end = [0; 12];
    input.seek(SeekFrom::End(-12))?;
    input.read_exact(&mut end)?;
    ensure!(
        input.metadata()?.len() <= 32 * 1024 * 1024
            && &header[..8] == b"\x89PNG\r\n\x1a\n"
            && &header[12..16] == b"IHDR"
            && &header[16..24] == b"\0\0\x04\0\0\0\x04\0"
            && &end == b"\0\0\0\0IEND\xaeB\x60\x82",
        "The artwork model returned an invalid image."
    );
    input.seek(SeekFrom::Start(0))?;
    Ok(())
}

fn publish(music: &Path, model: &str, seed: u32, source: &mut File) -> Result<std::path::PathBuf> {
    let dir = music.join("Artwork");
    fs::DirBuilder::new()
        .recursive(true)
        .mode(0o700)
        .create(&dir)
        .with_context(|| format!("Cannot create {}", dir.display()))?;
    let mut temp = tempfile::NamedTempFile::new_in(&dir)?;
    std::io::copy(source, &mut temp)?;
    temp.as_file().sync_all()?;
    let dest = dir.join(format!("{model}-{}-{seed}.png", now()));
    temp.persist_noclobber(&dest)
        .context("Could not save the original artwork.")?;
    Ok(dest)
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::domain::{Metadata, Recipe};
    use std::cell::RefCell;

    fn fresh(dir: &Path) -> Result<Library> {
        let lib = Library::open(dir)?;
        lib.set(
            "config",
            &json!({"models":dir.join("models"),"music":dir.join("audio")}),
        )?;
        Ok(lib)
    }

    fn completed(lib: &mut Library, source: &str, artwork: &str) -> Result<i64> {
        let recipe = Recipe {
            prompt: "Warm strings".into(),
            seed: Some(83),
            ..Default::default()
        };
        lib.enqueue(recipe, 1, None, &[])?;
        let job = lib.claim()?.unwrap();
        lib.finish_track(
            job.id,
            &Track {
                path: format!("take-{}.flac", job.id).into(),
                source: source.into(),
                recipe: job.recipe,
                meta: Metadata {
                    title: "Loop".into(),
                    cover: 3,
                    artwork: artwork.into(),
                    ..Default::default()
                },
                ..Default::default()
            },
        )
    }

    #[test]
    fn local_defaults_and_model_boundaries() -> Result<()> {
        let dir = tempfile::tempdir()?;
        let mut lib = fresh(dir.path())?;
        assert_eq!(
            lib.artwork_preferences()?,
            Preferences {
                model: "flux".into(),
                automatic: false
            }
        );
        completed(&mut lib, "generated", "")?;
        assert!(lib.cover_queue()?.is_null());
        for model in ["turbo", "../flux", ""] {
            assert!(
                lib.set_artwork_preferences(&Preferences {
                    model: model.into(),
                    automatic: false
                })
                .is_err()
            );
            assert!(validate(model, "Moonlight").is_err());
        }
        for model in ["flux", "qwen-image"] {
            let prefs = Preferences {
                model: model.into(),
                automatic: false,
            };
            lib.set_artwork_preferences(&prefs)?;
            assert_eq!(Library::open(dir.path())?.artwork_preferences()?, prefs);
            assert!(
                lib.set_artwork_preferences(&Preferences {
                    automatic: true,
                    ..prefs
                })
                .is_err()
            );
            assert!(!lib.artwork_preferences()?.automatic);
            assert!(
                Recipe {
                    model: model.into(),
                    prompt: "A song".into(),
                    ..Default::default()
                }
                .validate()
                .is_err()
            );
        }
        assert!(lib.saved_cover("../../outside").is_err());
        assert!(lib.saved_cover("")?.is_none());
        let _lock = crate::local::gpu_lock(&lib)?.unwrap();
        let err = generate(
            &lib,
            &Request {
                model: None,
                prompt: "night".into(),
                seed: None,
            },
            &mut |_, _| Ok(()),
        )
        .unwrap_err();
        assert!(err.to_string().contains("GPU"));
        Ok(())
    }

    #[test]
    fn background_cover_respects_cancellation_edits_and_undo() -> Result<()> {
        let dir = tempfile::tempdir()?;
        let mut lib = fresh(dir.path())?;
        lib.set("cover.defaults", &json!({"model":"flux","automatic":true}))?;
        let first = completed(&mut lib, "generated", "")?;
        let second = completed(&mut lib, "generated", "")?;
        completed(&mut lib, "import", "")?;
        completed(&mut lib, "generated", "1234567812345678")?;
        assert_eq!(lib.cover_queue()?["count"], 2);
        lib.set("paused", &true)?;
        assert!(!next(&mut lib, &|_| panic!("paused worker"))?);
        let mut lib = Library::open(dir.path())?;
        let rename = lib.edit(first, &json!({"title":"New name","rating":4}))?;
        let output = json!({"id":"0123456789abcdef"});
        finish(&mut lib, first, "flux", Ok(output.clone()), &|_| {})?;
        let t = lib.track(first)?;
        assert_eq!(t.meta.title, "New name");
        assert_eq!(t.meta.rating, 4);
        assert_eq!(t.meta.artwork, output["id"]);
        lib.apply(std::slice::from_ref(&rename), true)?;
        assert_eq!(lib.track(first)?.meta.title, "Loop");
        assert_eq!(lib.track(first)?.meta.artwork, output["id"]);
        lib.apply(&[rename], false)?;
        assert_eq!(lib.track(first)?.meta.artwork, output["id"]);
        assert_eq!(lib.cover_queue()?["track"], second);
        lib.edit(second, &json!({"cover":7}))?;
        assert!(lib.cover_queue()?.is_null());
        finish(&mut lib, second, "flux", Ok(output), &|_| {})?;
        assert_eq!(lib.track(second)?.meta.cover, 7);
        assert!(lib.track(second)?.meta.artwork.is_empty());
        Ok(())
    }

    #[test]
    fn failed_or_disabled_illustrations_do_not_retry_music() -> Result<()> {
        let dir = tempfile::tempdir()?;
        let mut lib = fresh(dir.path())?;
        lib.set("cover.defaults", &json!({"model":"flux","automatic":true}))?;
        let first = completed(&mut lib, "generated", "")?;
        let second = completed(&mut lib, "generated", "")?;
        let events = RefCell::new(Vec::new());
        assert!(next(&mut lib, &|e| events.borrow_mut().push(e))?);
        assert_eq!(events.borrow()[0]["event"], "coverFinished");
        assert_eq!(events.borrow()[0]["track"], first);
        assert!(events.borrow()[0]["error"].is_string());
        assert_eq!(lib.cover_queue()?["track"], second);
        lib.enable_model("qwen-image", false)?;
        assert_eq!(lib.cover_queue()?["count"], 1);
        lib.enable_model("flux", false)?;
        assert!(!lib.artwork_preferences()?.automatic);
        assert!(lib.cover_queue()?.is_null());
        assert!(lib.jobs()?.iter().all(|j| j.state == "complete"));
        assert_eq!(lib.tracks()?.len(), 2);
        Ok(())
    }

    #[test]
    fn accept_only_verified_png_after_shutdown_fault() -> Result<()> {
        let success = "Gen Tracks saved cover.png successfully.\n";
        assert!(saved_before_exit(Some(libc::SIGSEGV), success));
        assert!(!saved_before_exit(Some(libc::SIGTERM), success));
        assert!(!saved_before_exit(
            Some(libc::SIGSEGV),
            &success.replace("success", "failed")
        ));
        assert!(!saved_before_exit(
            Some(libc::SIGSEGV),
            "[I] sampling completed"
        ));
        let dir = tempfile::tempdir()?;
        let path = dir.path().join("cover.png");
        let result = Command::new("ffmpeg")
            .args([
                "-nostdin",
                "-v",
                "error",
                "-f",
                "lavfi",
                "-i",
                "color=c=red:s=1024x1024",
                "-frames:v",
                "1",
                "-update",
                "1",
            ])
            .arg(&path)
            .status()?;
        assert!(result.success());
        validate_png(&mut File::open(&path)?)?;
        verify_recovery(&path)?;
        let mut bytes = fs::read(&path)?;
        let idat = bytes
            .windows(4)
            .position(|sample| sample == b"IDAT")
            .unwrap();
        bytes[idat + 4] ^= 0xff;
        fs::write(&path, &bytes)?;
        validate_png(&mut File::open(&path)?)?;
        assert!(verify_recovery(&path).is_err());
        fs::write(&path, &bytes[..bytes.len() - 4])?;
        assert!(validate_png(&mut File::open(&path)?).is_err());
        Ok(())
    }

    #[test]
    fn progress_validation_and_vram_reserve() -> Result<()> {
        assert_eq!(progress("Loading |4/4", 4).0, "artLoading");
        let (stage, fraction) = progress("sampling started:\r |0/4\r |2/4 3.8s/it", 4);
        assert_eq!(stage, "artDrawing");
        assert!((fraction - 0.52).abs() < 0.001);
        assert_eq!(progress("sampling started:\r|20/20", 20).0, "artDecoding");
        assert_eq!(budget(Some(8192))?, "7.0");
        assert!(budget(Some(2000)).is_err());
        assert_eq!(budget(None)?, "-1");
        assert!(validate("flux", "  ").is_err());
        assert!(validate("qwen-image", "a\0b").is_err());
        assert!(validate("flux", &"音".repeat(2001)).is_err());
        let prompt = suggestion("Night", "Ambient", &"é".repeat(2048));
        assert!(prompt.contains("Ambient. Night."));
        validate("flux", &prompt)?;
        let mut bad = tempfile::tempfile()?;
        bad.set_len(24)?;
        assert!(validate_png(&mut bad).is_err());
        Ok(())
    }
}
