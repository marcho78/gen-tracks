//! Catalog capabilities describe the runners shipped or installed by this app.
//! A supported target is independent of the device available on the current host.
use super::{ARTWORK_MODELS, bundled, gguf, is_artwork};
use crate::{config::Config, domain::MODELS, podcast::voice, process::memory};
use anyhow::{Context, Result, ensure};
use serde_json::{Value, json};

#[derive(Clone, Copy, clap::ValueEnum, Debug, PartialEq, Eq, serde::Serialize)]
#[serde(rename_all = "lowercase")]
enum Target {
    Cpu,
    Amd,
    Intel,
    Nvidia,
    Vulkan,
    Cuda,
}

#[derive(clap::Args, Default)]
pub struct Query {
    /// Match any hardware target or backend, e.g. --device cpu,amd.
    #[arg(
        long,
        visible_alias = "hardware",
        value_enum,
        value_delimiter = ',',
        ignore_case = true
    )]
    device: Vec<Target>,
    /// Show only models that pass the checks on this machine.
    #[arg(long)]
    compatible: bool,
    /// Limit results to a single catalog.
    #[arg(long, value_parser = ["music", "artwork", "speech", "stems"], ignore_case = true)]
    kind: Option<String>,
    /// Search names, IDs, devices, backends and built-in voice names.
    #[arg(long, short = 'q', default_value = "")]
    query: String,
}

impl Query {
    pub fn list(&self, cfg: &Config) -> Value {
        let mut entries = Vec::new();
        let include = |kind| {
            self.kind
                .as_deref()
                .is_none_or(|k| k.eq_ignore_ascii_case(kind))
        };
        if include("music") {
            entries.extend(MODELS.map(|(id, name)| cfg.model_info(id, name)));
        }
        if include("artwork") {
            entries.extend(ARTWORK_MODELS.map(|(id, name)| cfg.model_info(id, name)));
        }
        if include("speech") {
            entries.extend(voice::entries(cfg));
        }
        if include("stems") {
            entries.push(crate::stems::info(cfg));
        }
        let words = self.query.to_lowercase();
        entries.retain(|entry| {
            (!self.compatible || entry["compatible"] == true)
                && (self.device.is_empty()
                    || self.device.iter().any(|d| {
                        entry["hardware"]
                            .as_array()
                            .is_some_and(|hw| hw.contains(&json!(d)))
                    }))
                && words.split_whitespace().all(|word| {
                    entry["search"]
                        .as_str()
                        .is_some_and(|text| text.contains(word))
                })
        });
        Value::Array(entries)
    }
}

fn audio_requirements(id: &str) -> Result<(u64, Option<u64>)> {
    // Keep these GPU thresholds in sync with the PyTorch worker in speech.py.
    Ok(match id {
        "kokoro" => (1, None),
        "qwen" => (6, Some(3300)),
        "chatterbox" => (8, Some(4000)),
        crate::stems::ID => (3, Some(2048)),
        _ => anyhow::bail!("Unknown audio engine."),
    })
}

// Package choice must survive temporary GPU pressure. The worker still checks
// free memory and uses the CPU for just this take when necessary.
pub(crate) fn cuda_runtime(id: &str) -> bool {
    audio_requirements(id)
        .ok()
        .and_then(|(_, min)| min)
        .is_some_and(|min| gguf::nvidia().is_some_and(|gpu| gpu.total >= min << 20))
}

pub(crate) fn audio_device(id: &str, cpu_only: bool) -> Result<gguf::Device> {
    let (ram_gib, vram_mib) = audio_requirements(id)?;
    let free = memory::check_start(id)?;
    if !cpu_only
        && let Some(min) = vram_mib
        && let Some(gpu) = gguf::nvidia()
        && gpu.free >= min << 20
    {
        return Ok(gpu);
    }
    ensure!(
        free >= ram_gib << 30,
        "Not enough system memory for CPU audio processing. Free at least {ram_gib} GiB."
    );
    Ok(gguf::Device {
        backend: "CPU",
        vendor: "",
        id: "CPU".into(),
        name: "CPU".into(),
        free,
        total: memory::total().unwrap_or(free),
        pci: String::new(),
        shared: false,
        fallback: None,
    })
}

// Conservative launch floors, not estimates of the peak for every duration.
// Only check before starting a new worker. A prepared one already owns VRAM.
fn check_cuda_memory(id: &str, gpu: &gguf::Device) -> Result<()> {
    let mib = match id {
        "minimax" => 6144,
        "flash" | "xl-turbo" | "xl-sft" => 4096,
        _ => 3072,
    };
    ensure!(
        gpu.total >= mib << 20,
        "This engine needs at least {mib} MiB of GPU memory. Choose a smaller model or a CPU engine."
    );
    ensure!(
        gpu.free >= mib << 20,
        "Not enough free VRAM. {} MiB is available, and this engine needs at least {mib} MiB to start. Stop other GPU workloads and retry.",
        gpu.free >> 20
    );
    Ok(())
}

pub(crate) fn cuda_profile(id: &str) -> Result<memory::Profile> {
    memory::check_start(id).map_err(crate::process::DeviceBlocked::from_error)?;
    gguf::rescan();
    let profile = memory::Profile::new(id);
    if let Some(gpu) = gguf::nvidia() {
        check_cuda_memory(id, &gpu).map_err(crate::process::DeviceBlocked::from_error)?;
        return Ok(profile.with_device(&gpu));
    }
    // Existing external runtimes may provide CUDA without nvidia-smi.
    Ok(profile)
}

pub(crate) fn describe(cfg: &Config, id: &str, info: &mut Value) {
    use Target::*;
    let (kind, targets, device): (_, &[Target], _) = match id {
        _ if bundled(id) => (
            if is_artwork(id) { "artwork" } else { "music" },
            if id == "minimax-gguf" && gguf::has_cuda_runner(cfg) {
                if cfg!(ggml_vulkan) {
                    &[Cpu, Amd, Intel, Nvidia, Vulkan, Cuda]
                } else {
                    &[Cpu, Nvidia, Cuda]
                }
            } else if cfg!(ggml_vulkan) {
                &[Cpu, Amd, Intel, Nvidia, Vulkan]
            } else {
                &[Cpu]
            },
            gguf::device(cfg, id, false),
        ),
        "kokoro" => ("speech", &[Cpu], audio_device(id, false)),
        "qwen" | "chatterbox" => (
            "speech",
            &[Cpu, Nvidia, Cuda],
            audio_device(id, info["cpuOnly"] == true),
        ),
        crate::stems::ID => (
            "stems",
            &[Cpu, Nvidia, Cuda],
            audio_device(id, info["cpuOnly"] == true),
        ),
        _ => (
            "music",
            &[Nvidia, Cuda],
            gguf::nvidia().context("An NVIDIA GPU with a working CUDA driver is required."),
        ),
    };
    info["kind"] = json!(kind);
    if bundled(id)
        && let Ok((vram, ram)) = gguf::requirements(id)
    {
        info["minimumVram"] = json!(vram);
        info["minimumRam"] = json!(ram);
        info["stagingBytes"] = json!(super::staging_bytes(id));
    }
    info["hardware"] = json!(targets);
    let needs_tools = info["requires"]
        .as_array()
        .is_some_and(|list| !list.is_empty());
    let cuda = targets == [Nvidia, Cuda];
    let memory_error = device.as_ref().ok().filter(|_| cuda).and_then(|gpu| {
        memory::check_start(id)
            .and_then(|_| check_cuda_memory(id, gpu))
            .err()
    });
    let busy = memory_error
        .as_ref()
        .or_else(|| device.as_ref().err())
        .is_some_and(|e| crate::process::memory_failure(&e.to_string()));
    info["hardwareSupported"] = json!(busy || (device.is_ok() && memory_error.is_none()));
    info["compatible"] = json!(device.is_ok() && memory_error.is_none() && !needs_tools);
    info["busy"] = json!(busy);
    if let Some(error) = memory_error {
        info["deviceError"] = json!(error.to_string());
    }
    match device {
        Ok(device) => info["device"] = json!(device),
        Err(error) => {
            info["deviceError"] = json!(error.to_string());
            if bundled(id) && !busy {
                info["enabled"] = json!(false);
                if info["ready"] == true {
                    info["reason"] = json!(error.to_string());
                }
            }
        }
    }
    // Both the desktop and CLI use this offline search index. Avoid matching
    // unrelated strings such as a username in a path or an error message.
    let mut search = format!("{id} {} {kind}", info["name"].as_str().unwrap_or_default());
    for field in ["hardware", "voices"] {
        if let Some(items) = info[field].as_array() {
            for label in items.iter().filter_map(Value::as_str) {
                search.push(' ');
                search.push_str(label);
            }
        }
    }
    info["search"] = json!(search.to_lowercase());
}
