use crate::domain::MODELS;
use anyhow::{Context, Result, ensure};
use serde::{Deserialize, Serialize};
use serde_json::{Value, json};
use std::{
    env, fs,
    os::unix::fs::{DirBuilderExt, PermissionsExt},
    path::{Path, PathBuf},
};

#[derive(Clone, Debug, Serialize, Deserialize)]
pub struct Config {
    pub models: PathBuf,
    #[serde(default)]
    pub gguf_backend: crate::models::gguf::Backend,
    #[serde(default)]
    pub gguf_gpu: String,
    #[serde(skip)]
    pub disabled: std::collections::BTreeSet<String>,
    pub music: PathBuf,
    #[serde(default = "enabled")]
    pub automatic_backups: bool,
    #[serde(default)]
    pub notifications: bool,
}
fn enabled() -> bool {
    true
}

pub fn home() -> Result<PathBuf> {
    env::var_os("HOME")
        .map(PathBuf::from)
        .context("The home directory is unavailable.")
}

pub fn data_dir() -> Result<PathBuf> {
    let d = env::var_os("GEN_TRACKS_HOME").map(PathBuf::from).unwrap_or(
        env::var_os("XDG_DATA_HOME")
            .map(PathBuf::from)
            .unwrap_or(home()?.join(".local/share"))
            .join("gen-tracks"),
    );
    fs::DirBuilder::new()
        .recursive(true)
        .mode(0o700)
        .create(&d)
        .with_context(|| format!("Cannot open {}", d.display()))?;
    Ok(d.canonicalize()?)
}

pub fn flash_bin(root: &Path) -> PathBuf {
    ["bin/acemusic", "target/release/acemusic"]
        .into_iter()
        .map(|p| root.join(p))
        .find(|p| p.is_file())
        .unwrap_or(root.join("bin/acemusic"))
}

pub fn step_lm(model: &str) -> &'static str {
    if model.starts_with("xl-") {
        "acestep-5Hz-lm-1.7B"
    } else {
        "acestep-5Hz-lm-0.6B"
    }
}

pub fn is_executable(path: &Path) -> bool {
    path.metadata()
        .is_ok_and(|m| m.is_file() && m.permissions().mode() & 0o111 != 0)
}

pub fn installed(name: &str) -> bool {
    env::var_os("PATH")
        .is_some_and(|paths| env::split_paths(&paths).any(|p| is_executable(&p.join(name))))
}

impl Config {
    pub fn defaults() -> Result<Self> {
        Ok(Self {
            disabled: Default::default(),
            gguf_backend: Default::default(),
            gguf_gpu: String::new(),
            automatic_backups: true,
            notifications: false,
            models: env::var_os("GEN_TRACKS_MODELS")
                .map(PathBuf::from)
                .unwrap_or(home()?.join("Models")),
            music: env::var_os("GEN_TRACKS_AUDIO")
                .map(PathBuf::from)
                .unwrap_or(home()?.join("Music/Gen Tracks")),
        })
    }
    pub fn validate(&self) -> Result<()> {
        ensure!(
            self.models.is_absolute() && (!self.models.exists() || self.models.is_dir()),
            "Choose an absolute models directory."
        );
        ensure!(
            self.music.is_absolute() && (!self.music.exists() || self.music.is_dir()),
            "Choose an absolute audio directory."
        );
        Ok(())
    }

    pub fn step(&self) -> PathBuf {
        let existing = self.models.join("ACE-Step-1.5");
        let managed = self.managed("turbo");
        if !is_executable(&existing.join(".venv/bin/python"))
            && managed.join(".runtime-v1").is_file()
        {
            managed
        } else {
            existing
        }
    }
    pub fn flash(&self) -> PathBuf {
        self.model_path("flash")
    }

    pub fn check(&self, id: &str) -> Result<()> {
        self.require_enabled(id)?;
        self.available(id)
    }

    pub(crate) fn check_ace(&self, id: &str, root: &Path) -> Result<()> {
        let require = |p: PathBuf| -> Result<()> {
            ensure!(
                p.metadata().is_ok_and(|m| m.is_file() && m.len() > 0),
                "Missing or empty file at {}",
                p.display()
            );
            Ok(())
        };
        let python = root.join(".venv/bin/python");
        ensure!(
            is_executable(&python),
            "Python environment unavailable at {}",
            python.display()
        );
        if id == "flash" {
            ensure!(
                is_executable(&flash_bin(root)),
                "ACE Music CLI missing in {}",
                root.display()
            );
            for file in [
                "lm-int4/model.safetensors",
                "dit/weights.safetensors",
                "decoder/weights.safetensors",
            ] {
                require(root.join("models").join(file))?;
            }
        } else {
            let checkpoints = root.join("checkpoints");
            require(root.join("acestep/inference.py"))?;
            for file in [
                "vae/diffusion_pytorch_model.safetensors",
                "Qwen3-Embedding-0.6B/model.safetensors",
            ] {
                require(checkpoints.join(file))?;
            }
            require(checkpoints.join(step_lm(id)).join("model.safetensors"))?;
            let dit = checkpoints.join(format!("acestep-v15-{id}"));
            require(dit.join("config.json"))?;
            if dit.join("model.safetensors").is_file() {
                require(dit.join("model.safetensors"))?;
            } else {
                let index = dit.join("model.safetensors.index.json");
                require(index.clone())?;
                let data: Value = serde_json::from_reader(fs::File::open(&index)?)?;
                let map = data["weight_map"]
                    .as_object()
                    .context("Unreadable model index")?;
                let files: std::collections::HashSet<_> =
                    map.values().filter_map(Value::as_str).collect();
                ensure!(!files.is_empty(), "Model index is empty.");
                for file in files {
                    require(dit.join(file))?;
                }
            }
        }
        Ok(())
    }
    pub fn info(&self) -> Value {
        let models: Vec<Value> = MODELS
            .into_iter()
            .map(|(id, name)| self.model_info(id, name))
            .collect();
        let artwork = crate::models::ARTWORK_MODELS.map(|(id, name)| self.model_info(id, name));
        let overrides: Vec<_> = ["GEN_TRACKS_BACKEND", "GEN_TRACKS_GPU"]
            .into_iter()
            .filter(|name| std::env::var_os(name).is_some())
            .collect();
        json!({"models":models, "artworkModels":artwork, "gpuDevices":crate::models::gguf::devices(),
            "cudaAvailable":crate::models::gguf::nvidia().is_some(),
            "deviceOverrides":overrides, "genres":crate::assist::GENRES, "cloud":crate::cloud::usage::catalog(),
            "config":self, "ffmpeg":installed("ffmpeg"),"ffprobe":installed("ffprobe"),
            "canNotify":installed("notify-send"),"stems":crate::stems::info(self),"assistant":crate::assist::info(self)})
    }
}
