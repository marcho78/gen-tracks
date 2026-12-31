use crate::{
    config::{Config, flash_bin},
    domain::Recipe,
    engine::Report,
    process::Worker,
};
use anyhow::{Context, Result, bail, ensure};
use serde_json::{Value, json};
use std::{
    fs::{self, File},
    io::{self, Read, Write},
    net::TcpListener,
    path::Path,
    process::Stdio,
    thread,
    time::{Duration, Instant},
};

// The application starts its own short-lived Flash instance on loopback.
// The user's resident service, its settings and its outputs are independent.
pub struct Flash {
    worker: Worker,
    origin: String,
    http: ureq::Agent,
}

fn parameters(r: &Recipe) -> Value {
    let opts = r.tuning();
    let mut payload = json!({
        "caption":r.caption(),"duration":r.seconds,"seed":r.seed,
        "lyrics":if r.instrumental {""} else {&r.lyrics},
        "abc":false,"music":true,"streaming":opts.streaming,
        "batch":1,"concurrency":1,"steps":opts.steps,"sampler":opts.sampler,"cfg_scale":opts.guidance,
        "sampling":{"music":{"temperature":opts.temperature,"top_p":opts.top_p,"top_k":opts.top_k}}
    });
    if r.bpm != 0 {
        payload["bpm"] = json!(r.bpm);
    }
    if !r.key.is_empty() {
        payload["keyscale"] = json!(r.key);
    }
    if !opts.meter.is_empty() {
        payload["timesignature"] = json!(opts.meter);
    }
    if !r.instrumental && !r.language.is_empty() && r.language != "unknown" {
        payload["language"] = json!(r.language);
    }
    payload
}

impl Flash {
    pub fn check(&self) -> Result<()> {
        self.worker.check()
    }
    pub fn launch(config: &Config, dir: &Path, report: &mut Report<'_>) -> Result<Self> {
        let root = tempfile::Builder::new().prefix(".flash-").tempdir_in(dir)?;
        let project = config.flash();
        let port = TcpListener::bind(("127.0.0.1", 0))?.local_addr()?.port();
        let origin = format!("http://127.0.0.1:{port}");
        let mut command = Worker::model_command(flash_bin(&project));
        command
            .current_dir(&project)
            .args(["serve", "--model", "flash", "--port"])
            .arg(port.to_string())
            .arg("--models")
            .arg(project.join("models"))
            .arg("--out")
            .arg(root.path().join("outputs"))
            .env("ACEMUSIC_HOST", &origin)
            .env("ACEMUSIC_PYTHON", project.join(".venv/bin/python"))
            .env("XDG_CONFIG_HOME", root.path().join("config"))
            .stdin(Stdio::null())
            .stdout(Stdio::from(File::create(root.path().join("service.log"))?));
        let profile = crate::models::hardware::cuda_profile("flash")?
            .with_language(&project.join("models"), "lm-int4");
        let worker = Worker::spawn(command, root, Some(profile))?;
        let http = ureq::Agent::config_builder()
            .proxy(None)
            .max_redirects(0)
            .http_status_as_error(false)
            .timeout_global(Some(Duration::from_secs(90)))
            .build()
            .into();
        let flash = Self {
            worker,
            origin,
            http,
        };
        let started = Instant::now();
        loop {
            flash.worker.check()?;
            report("loading", 0.03)?;
            if let Ok(info) = flash.request("/api/info", None) {
                match info["readiness"].as_str() {
                    Some("ready") => {
                        ensure!(
                            info["model"].as_str().is_none_or(|m| m == "flash"),
                            "Incorrect Flash service."
                        );
                        break;
                    }
                    Some("failed") => bail!("Flash failed to load. {}", flash.worker.reason()),
                    _ => {}
                }
            }
            ensure!(
                started.elapsed() < Duration::from_secs(420),
                "Flash did not become ready. {}",
                flash.worker.reason()
            );
            thread::sleep(Duration::from_millis(450));
        }
        Ok(flash)
    }
    fn request(&self, route: &str, payload: Option<Value>) -> Result<Value> {
        let url = format!("{}{route}", self.origin);
        let mut reply = match payload {
            None => self.http.get(&url).call()?,
            Some(body) => self
                .http
                .post(&url)
                .header("Content-Type", "application/json")
                .send(body.to_string().as_bytes())?,
        };
        let status = reply.status();
        let text = reply.body_mut().read_to_string()?;
        let v: Value = serde_json::from_str(&text).context("Invalid Flash service response.")?;
        ensure!(
            status.is_success(),
            "Flash: {}",
            v["error"].as_str().unwrap_or("Bad service response")
        );
        Ok(v)
    }
    // Flash exposes interleaved stereo f32le samples before exporting the
    // final mix. Fetch one bounded clip, owned by this job's temporary folder.
    fn clip(&self, id: &str, samples: u32, path: &Path) -> Result<()> {
        let mut reply = self
            .http
            .get(format!(
                "{}/api/sessions/{id}/pcm?start=0&end={samples}&mix=preview",
                self.origin
            ))
            .call()?;
        ensure!(reply.status().is_success(), "Preview unavailable.");
        write_preview(reply.body_mut().as_reader(), samples, path)
    }

    pub fn render(
        &mut self,
        r: &Recipe,
        path: &Path,
        report: &mut Report<'_>,
        preview: &dyn Fn(&Path, f64),
    ) -> Result<Value> {
        let created = self.request("/api/sessions", Some(parameters(r)))?;
        let id = created["id"]
            .as_str()
            .context("Flash did not provide a session ID.")?;
        ensure!(
            !id.is_empty() && id.chars().all(|c| c.is_ascii_hexdigit() || c == '-'),
            "Invalid session ID."
        );
        let mut offset = 0;
        let mut plan = json!({});
        let mut last_error = String::new();
        let mut progress = 0.08;
        let mut stage = "planning";
        let mut preview_pending = r.tuning().streaming && r.seconds >= 30;
        let mut available = 0;
        loop {
            if let Err(e) = report(stage, progress) {
                let _ = self.request(&format!("/api/sessions/{id}/stop"), Some(json!({})));
                return Err(e);
            }
            self.worker.check()?;
            let data = self.request(
                &format!("/api/sessions/{id}/events?since={offset}&progress=1"),
                None,
            )?;
            if let Some(events) = data["events"].as_array() {
                offset += events.len();
                for e in events {
                    match e["event"].as_str() {
                        Some("metadata") => plan = e["metadata"].clone(),
                        Some("error") => {
                            last_error = e["message"].as_str().unwrap_or_default().to_owned()
                        }
                        Some("audio") => {
                            available = available.max(e["end"].as_u64().unwrap_or_default());
                            let len = available as f64 / 48000.0;
                            progress = progress
                                .max((0.12 + 0.8 * len / r.seconds as f64).min(0.92) as f32);
                            stage = "decode";
                        }
                        Some("lm_progress") if e["stage"] == "music" => {
                            stage = "composing";
                            progress = progress.max(0.12);
                        }
                        _ => {}
                    }
                }
            }
            let live = &data["progress"];
            if let (Some(n), Some(total)) = (live["current"].as_f64(), live["total"].as_f64())
                && total > 0.0
                && live["stage"] == "music"
            {
                progress = progress.max((0.12 + 0.74 * (n / total).min(1.0)) as f32);
                stage = "composing";
            }
            if preview_pending && available >= 48000 * 10 && data["status"] != "complete" {
                let frames = available.min(48000 * 24) as u32;
                let clip = path.with_extension("preview.wav");
                // A missing preview must never spoil a complete render.
                if self.clip(id, frames, &clip).is_ok() {
                    preview(&clip, frames as f64 / 48000.0);
                }
                preview_pending = false;
            }
            match data["status"].as_str() {
                Some("complete") => break,
                Some("failed" | "stopped" | "paused") => {
                    bail!("Flash stopped. {last_error} {}", self.worker.reason())
                }
                _ => thread::sleep(Duration::from_millis(400)),
            }
        }
        report("encoding", 0.94)?;
        let mut response = self
            .http
            .get(format!("{}/api/sessions/{id}/flac", self.origin))
            .call()?;
        ensure!(
            response.status().is_success(),
            "Flash could not export its audio."
        );
        let mut file = fs::File::create(path)?;
        io::copy(&mut response.body_mut().as_reader(), &mut file)?;
        // After a successful export the transient raw sessions can be large.
        // The owned service's library knows how to remove them safely.
        let _ = self.request(
            "/api/library",
            Some(json!({"action":"delete_song","id":id})),
        );
        Ok(plan)
    }
}

// IEEE float WAV. Qt Multimedia opens this like any other local audio file.
fn write_preview(mut raw: impl Read, samples: u32, path: &Path) -> Result<()> {
    ensure!(
        samples > 0 && samples <= 48000 * 24,
        "Invalid preview duration."
    );
    let size = samples * 8;
    let mut file = File::create(path)?;
    file.write_all(b"RIFF")?;
    file.write_all(&(36 + size).to_le_bytes())?;
    file.write_all(b"WAVEfmt ")?;
    file.write_all(&16_u32.to_le_bytes())?;
    file.write_all(&3_u16.to_le_bytes())?;
    file.write_all(&2_u16.to_le_bytes())?;
    file.write_all(&48000_u32.to_le_bytes())?;
    file.write_all(&(48000_u32 * 8).to_le_bytes())?;
    file.write_all(&8_u16.to_le_bytes())?;
    file.write_all(&32_u16.to_le_bytes())?;
    file.write_all(b"data")?;
    file.write_all(&size.to_le_bytes())?;
    let count = io::copy(&mut raw.by_ref().take(size.into()), &mut file)?;
    ensure!(count == u64::from(size), "Short preview response.");
    file.flush()?;
    Ok(())
}

#[cfg(test)]
mod tests {
    #[test]
    fn preview_is_a_bounded_playable_stereo_file() -> anyhow::Result<()> {
        let dir = tempfile::tempdir()?;
        let path = dir.path().join("preview.wav");
        super::write_preview(std::io::repeat(0), 48000, &path)?;
        let track = crate::audio::inspect(&path)?;
        assert_eq!(
            (track.channels, track.sample_rate, track.duration),
            (2, 48000, 1.0)
        );
        assert!(super::write_preview(std::io::empty(), 48000, &path).is_err());
        Ok(())
    }
    use super::*;
    #[test]
    fn flash_translates_user_settings_without_backend_batching() {
        let mut r = Recipe {
            prompt: "Bell tones".into(),
            genre: "Ambient".into(),
            bpm: 95,
            lyrics: "unused".into(),
            ..Default::default()
        };
        let mut s = r.tuning();
        s.steps = 19;
        s.streaming = false;
        s.temperature = 0.65;
        r.settings = Some(s);
        let data = parameters(&r);
        assert_eq!(data["steps"], 19);
        assert_eq!(data["streaming"], false);
        assert_eq!(data["concurrency"], 1);
        assert_eq!(data["lyrics"], "");
        assert_eq!(data["bpm"], 95);
        assert_eq!(data["caption"], "Ambient, Bell tones");
    }
}
