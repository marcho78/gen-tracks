use crate::{
    config::{Config, step_lm},
    domain::Recipe,
    engine::Report,
    process::Worker,
};
use anyhow::{Context, Result, bail};
use serde_json::{Value, json};
use std::{
    io::{BufRead, BufReader, Write},
    path::Path,
    process::Stdio,
    sync::mpsc::{self, Receiver, RecvTimeoutError},
    thread,
    time::Duration,
};

pub struct Step {
    worker: Worker,
    lines: Receiver<Value>,
}

impl Step {
    pub fn launch(config: &Config, recipe: &Recipe, dir: &Path) -> Result<Self> {
        let root = tempfile::Builder::new().prefix(".step-").tempdir_in(dir)?;
        let script = root.path().join("render.py");
        std::fs::write(&script, include_str!("step_worker.py"))?;
        let project = config.model_path(&recipe.model);
        let lm = step_lm(&recipe.model);
        let thinking = recipe.tuning().thinking;
        let mut command = Worker::model_command(project.join(".venv/bin/python"));
        command
            .current_dir(&project)
            .arg("-u")
            .arg(script)
            .arg(&recipe.model)
            .arg(lm)
            .arg(if thinking { "yes" } else { "no" })
            .env("ACESTEP_GENERATION_TIMEOUT", "3600")
            .stdin(Stdio::piped())
            .stdout(Stdio::piped());
        let mut profile = crate::models::hardware::cuda_profile(&recipe.model)?;
        if thinking {
            profile = profile.with_language(&project.join("checkpoints"), lm);
        }
        let mut worker = Worker::spawn(command, root, Some(profile))?;
        let pipe = worker
            .stdout
            .take()
            .context("Missing ACE-Step progress channel.")?;
        let (tx, lines) = mpsc::channel();
        thread::spawn(move || {
            for line in BufReader::new(pipe).lines().map_while(Result::ok) {
                if let Some(json) = line.strip_prefix("GT:")
                    && let Ok(event) = serde_json::from_str(json)
                    && tx.send(event).is_err()
                {
                    break;
                }
            }
        });
        Ok(Self { worker, lines })
    }
    pub fn check(&self) -> Result<()> {
        self.worker.check()
    }
    pub fn ready(&self, report: &mut Report<'_>) -> Result<()> {
        loop {
            self.worker.check_memory()?;
            match self.lines.recv_timeout(Duration::from_millis(200)) {
                Ok(msg) if msg["ready"] == true => return Ok(()),
                Ok(msg) if msg["error"].is_string() => bail!("ACE-Step: {}", msg["error"]),
                Ok(msg) => crate::local::forward(&msg, report)?,
                Err(RecvTimeoutError::Timeout) => {
                    report("", 0.)?;
                    self.worker.check()?;
                }
                Err(RecvTimeoutError::Disconnected) => {
                    bail!("ACE-Step stopped. {}", self.worker.reason())
                }
            }
        }
    }
    pub fn render(
        &mut self,
        r: &Recipe,
        path: &Path,
        region: Option<Value>,
        report: &mut Report<'_>,
    ) -> Result<Value> {
        let reference = if let Some(reference) = &r.reference {
            report("reference", 0.06)?;
            let clip = path.with_extension("reference.wav");
            crate::audio::prepare_reference(reference, &clip)?;
            Some(clip)
        } else {
            None
        };
        let input = self
            .worker
            .stdin
            .as_mut()
            .context("ACE-Step input unavailable.")?;
        let mut recipe = r.clone();
        recipe.settings = Some(r.tuning());
        writeln!(
            input,
            "{}",
            json!({"recipe":recipe,"caption":r.caption(),"output":path,"reference_audio":reference,"region":region})
        )?;
        input.flush()?;
        loop {
            self.worker.check_memory()?;
            match self.lines.recv_timeout(Duration::from_millis(300)) {
                Ok(msg) => {
                    if msg["ready"] == true {
                        continue;
                    }
                    if let Some(error) = msg["error"].as_str() {
                        bail!("ACE-Step: {error}")
                    }
                    if msg["done"] == true {
                        return Ok(msg["metadata"].clone());
                    }
                    report(
                        msg["stage"].as_str().unwrap_or("diffusion"),
                        msg["fraction"].as_f64().unwrap_or(0.0) as f32,
                    )?;
                }
                Err(RecvTimeoutError::Timeout) => {
                    report("", 0.0)?;
                    self.worker.check()?;
                }
                Err(RecvTimeoutError::Disconnected) => {
                    bail!("ACE-Step stopped. {}", self.worker.reason())
                }
            }
        }
    }
}
