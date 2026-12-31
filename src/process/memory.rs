//! Read-only snapshots for this library's local inference processes. A record
//! in the existing private work directory lets a second window or the CLI see
//! a render. It is never used to decide which processes to signal.
use super::limits::{self, Budget};
use serde::{Deserialize, Serialize};
use serde_json::{Value, json};
use std::{fs, io, path::Path};

#[derive(Serialize, Deserialize)]
pub struct Profile {
    pub(super) model: String,
    language_model: Option<String>,
    architecture: Option<String>,
    #[serde(default, skip_serializing_if = "Option::is_none")]
    device: Option<Value>,
}

impl Profile {
    pub fn new(model: &str) -> Self {
        Self {
            model: model.into(),
            language_model: None,
            architecture: None,
            device: None,
        }
    }
    pub fn with_device(mut self, d: &crate::models::gguf::Device) -> Self {
        self.device = Some(
            json!({"backend": d.backend, "name": d.name, "id":d.id, "pci":d.pci, "shared":d.shared, "total":d.total}),
        );
        self
    }
    pub fn with_encoder(mut self, name: &str) -> Self {
        self.language_model = Some(name.to_owned());
        self
    }
    pub fn with_language(mut self, dir: &Path, checkpoint: &str) -> Self {
        // An existing user installation can differ from our bundled catalog.
        // Only label architectures reported by its actual checkpoint.
        let path = dir.join(checkpoint).join("config.json");
        if path
            .metadata()
            .is_ok_and(|m| m.is_file() && m.len() <= 1024 * 1024)
            && let Ok(data) = fs::read(path)
            && let Ok(config) = serde_json::from_slice::<Value>(&data)
            && let Some(kind) = config["model_type"].as_str()
            && kind.len() <= 64
            && kind
                .chars()
                .all(|c| c.is_ascii_alphanumeric() || matches!(c, '-' | '_' | '.'))
        {
            self.architecture = Some(kind.to_owned());
        }
        self.language_model = (checkpoint != self.model).then(|| checkpoint.to_owned());
        self
    }
}

#[derive(Serialize, Deserialize)]
struct Record {
    pid: u32,
    started: u64,
    #[serde(flatten)]
    profile: Profile,
}

struct Process {
    session: u32,
    started: u64,
    live: bool,
}

fn parse_stat(stat: &str) -> Option<Process> {
    // The command in parentheses can itself contain spaces or parentheses.
    let mut fields = stat.rsplit_once(')')?.1.split_ascii_whitespace();
    let live = !matches!(fields.next()?, "Z" | "X");
    let session = fields.nth(2)?.parse().ok()?; // field 6
    let started = fields.nth(15)?.parse().ok()?; // field 22
    Some(Process {
        session,
        started,
        live,
    })
}

fn process(pid: u32) -> Option<Process> {
    let stat = fs::read(format!("/proc/{pid}/stat")).ok()?;
    parse_stat(&String::from_utf8_lossy(&stat))
}

pub(super) fn register(dir: &Path, pid: u32, profile: Profile) -> anyhow::Result<()> {
    let Some(proc) = process(pid) else {
        return Ok(());
    };
    let entry = Record {
        pid,
        started: proc.started,
        profile,
    };
    let pending = dir.join("worker.tmp");
    fs::write(&pending, serde_json::to_vec(&entry)?)?;
    fs::rename(pending, dir.join("worker.json"))?;
    Ok(())
}

pub(super) fn members(session: u32) -> io::Result<Vec<u32>> {
    let mut pids: Vec<_> = fs::read_dir("/proc")?
        .flatten()
        .filter_map(|entry| entry.file_name().to_str()?.parse().ok())
        .filter(|&pid| process(pid).is_some_and(|p| p.live && p.session == session))
        .collect();
    pids.sort_unstable();
    Ok(pids)
}

fn kb(data: &str, field: &str) -> Option<u64> {
    data.lines()
        .find_map(|line| line.strip_prefix(field))?
        .split_ascii_whitespace()
        .next()?
        .parse::<u64>()
        .ok()?
        .checked_mul(1024)
}

fn host_available() -> Option<u64> {
    fs::read_to_string("/proc/meminfo")
        .ok()
        .and_then(|s| kb(&s, "MemAvailable:"))
}

fn effective(host: Option<u64>, budget: Option<Budget>) -> Option<u64> {
    host.into_iter().chain(budget.map(|b| b.available)).min()
}

pub fn available() -> Option<u64> {
    effective(host_available(), Budget::current())
}

pub fn total() -> Option<u64> {
    let host = fs::read_to_string("/proc/meminfo")
        .ok()
        .and_then(|s| kb(&s, "MemTotal:"));
    host.into_iter()
        .chain(Budget::current().map(|b| b.capacity))
        .min()
}

fn resident() -> u64 {
    fs::read_to_string("/proc/self/status")
        .ok()
        .and_then(|status| kb(&status, "VmRSS:"))
        .unwrap_or_default()
}

pub fn render_room() -> u64 {
    limits::render_room(available().unwrap_or_default(), resident())
}

pub fn check_start(model: &str) -> anyhow::Result<u64> {
    check_loading_room(
        host_available(),
        Budget::current(),
        resident(),
        crate::models::staging_bytes(model),
    )
}

fn check_loading_room(
    host: Option<u64>,
    budget: Option<Budget>,
    rss: u64,
    needed: u64,
) -> anyhow::Result<u64> {
    let bytes = limits::render_room(effective(host, budget).unwrap_or_default(), rss);
    if bytes < needed.max(1)
        && let (Some(host), Some(budget)) = (host, budget)
        && limits::render_room(host, rss) >= needed.max(1)
    {
        anyhow::bail!(
            "App memory limit ({} MiB). {} MiB left for rendering, {} MiB estimated for loading. The computer has {} MiB available. Check the memory limit set by the launcher or service.",
            budget.capacity >> 20,
            bytes >> 20,
            needed.div_ceil(1 << 20),
            host >> 20
        );
    }
    anyhow::ensure!(
        bytes > 0 && bytes >= needed,
        "Not enough system memory to load this model. {} MiB available for rendering, {} MiB estimated for loading.",
        bytes >> 20,
        needed.div_ceil(1 << 20)
    );
    Ok(bytes)
}

pub(super) fn check_running() -> anyhow::Result<()> {
    anyhow::ensure!(
        render_room() > 0,
        "Not enough system memory. Stopped the local model to keep the desktop responsive."
    );
    Ok(())
}

fn ram(pid: u32) -> Option<u64> {
    // Proportional set size accounts for shared pages only once across helpers.
    kb(
        &fs::read_to_string(format!("/proc/{pid}/smaps_rollup")).ok()?,
        "Pss:",
    )
}

fn vram(data: &str, pid: u32) -> Option<u64> {
    let mut total = 0_u64;
    for line in data.lines().filter(|line| !line.is_empty()) {
        let (owner, mib) = line.split_once(',')?;
        if owner.trim().parse::<u32>().ok()? == pid {
            total = total.checked_add(mib.trim().parse::<u64>().ok()?)?;
        }
    }
    total.checked_mul(1024 * 1024)
}

// A Vulkan process can own several file descriptors for the same DRM
// client. Count resident VRAM only once per client and device.
fn drm_vram(infos: impl Iterator<Item = String>) -> Option<u64> {
    let mut seen = std::collections::HashSet::new();
    let mut total = 0_u64;
    for info in infos {
        let field = |key: &str| {
            info.lines()
                .find_map(|line| line.strip_prefix(key))
                .map(str::trim)
        };
        let Some(memory) = field("drm-resident-vram:") else {
            continue;
        };
        let key = (
            field("drm-pdev:").unwrap_or_default().to_owned(),
            field("drm-client-id:")?.to_owned(),
        );
        if !seen.insert(key) {
            continue;
        }
        let mut parts = memory.split_ascii_whitespace();
        let size = parts.next()?.parse::<u64>().ok()?;
        let unit = match parts.next() {
            Some("KiB") => 1024,
            Some("MiB") => 1024 * 1024,
            Some("B") | None => 1,
            _ => return None,
        };
        total = total.checked_add(size.checked_mul(unit)?)?;
    }
    (!seen.is_empty()).then_some(total)
}

impl Record {
    fn current(&self) -> bool {
        process(self.pid).is_some_and(|p| p.session == self.pid && p.started == self.started)
    }
}

#[derive(Serialize)]
struct Usage {
    pid: u32,
    name: String,
    ram: Option<u64>,
    vram: Option<u64>,
}

fn usage(session: u32, pid: u32, gpu: Option<&str>) -> Option<Usage> {
    // Only expose the executable name. Arguments and environments may
    // contain private paths, prompts or credentials.
    let name = fs::read_to_string(format!("/proc/{pid}/comm"))
        .unwrap_or_default()
        .trim()
        .to_owned();
    let ram = ram(pid);
    let vram = if let Some(data) = gpu {
        vram(data, pid)
    } else {
        fs::read_dir(format!("/proc/{pid}/fdinfo"))
            .ok()
            .and_then(|files| {
                drm_vram(
                    files
                        .flatten()
                        .filter_map(|f| fs::read_to_string(f.path()).ok()),
                )
            })
    };
    // A short-lived helper may be gone by the time the sample is ready.
    let current = process(pid)?;
    (current.live && current.session == session).then_some(Usage {
        pid,
        name,
        ram,
        vram,
    })
}

pub fn workers(dir: &Path, gpu_sample: impl FnOnce() -> Option<String>) -> Option<Vec<Value>> {
    // A missing procfs means monitoring is unavailable, never a claim of zero use.
    process(std::process::id())?;
    let mut records = vec![];
    for entry in fs::read_dir(dir).ok()?.flatten() {
        let name = entry.file_name();
        if ![".step-", ".flash-", ".helper-"]
            .iter()
            .any(|prefix| name.to_string_lossy().starts_with(prefix))
            || !entry.file_type().ok()?.is_dir()
        {
            continue;
        }
        let path = entry.path().join("worker.json");
        if path
            .symlink_metadata()
            .is_ok_and(|m| m.is_file() && m.len() <= 1024)
            && let Ok(bytes) = fs::read(path)
            && let Ok(record) = serde_json::from_slice::<Record>(&bytes)
            && record.current()
        {
            records.push(record);
        }
    }
    let gpu = if records.is_empty() {
        None
    } else {
        gpu_sample()
    };
    let mut result = vec![];
    for r in records {
        let device = r.profile.device.as_ref();
        let gpu = gpu.as_deref().filter(|_| {
            device.is_none_or(|d| {
                d["backend"] == "CUDA"
                    || d["name"]
                        .as_str()
                        .is_some_and(|name| name.to_ascii_lowercase().contains("nvidia"))
            })
        });
        let processes: Vec<_> = members(r.pid)
            .ok()?
            .into_iter()
            .filter_map(|pid| usage(r.pid, pid, gpu))
            .collect();
        let ram: Option<u64> = processes.iter().map(|p| p.ram).sum();
        let vram: Option<u64> = if gpu.is_some() {
            processes.iter().map(|p| p.vram).sum()
        } else {
            // Helpers without a DRM client do not own any allocations.
            processes
                .iter()
                .filter_map(|p| p.vram)
                .reduce(u64::saturating_add)
        };
        if !processes.is_empty() && r.current() {
            result.push(
                json!({"model":r.profile.model,"device":device,"language_model":r.profile.language_model,
                "architecture":r.profile.architecture,"pid":r.pid,
                "processes":processes,"ram":ram,"vram":vram}),
            );
        }
    }
    Some(result)
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::process::Worker;
    use anyhow::Result;
    use std::{
        io::{BufRead, BufReader},
        process::{Command, Stdio},
    };

    #[test]
    fn distinguish_launcher_limits_from_low_host_memory() {
        let limit = Some(Budget {
            capacity: 768 << 20,
            available: 500 << 20,
        });
        let check = |host, budget| check_loading_room(Some(host), budget, 400 << 20, 2 << 30);
        let capped = check(77 << 30, limit).unwrap_err().to_string();
        assert!(capped.starts_with("App memory limit (768 MiB)"));
        assert!(capped.contains("100 MiB left"));
        assert!(super::super::memory_failure(&capped));
        for budget in [limit, None] {
            assert!(
                check(1 << 30, budget)
                    .unwrap_err()
                    .to_string()
                    .starts_with("Not enough system memory")
            );
        }
        assert!(check(77 << 30, None).unwrap() > 2 << 30);
    }

    fn launch(dir: &Path, code: &str) -> Result<Worker> {
        let mut cmd = Command::new("python3");
        cmd.args(["-I", "-u", "-c", code]).stdout(Stdio::piped());
        let root = tempfile::Builder::new().prefix(".step-").tempdir_in(dir)?;
        let profile = Profile::new("xl-sft").with_language(dir, "acestep-5Hz-lm-1.7B");
        Worker::spawn(cmd, root, Some(profile))
    }

    #[test]
    fn process_names_and_missing_sensors() {
        let sample = "562 (encoder ) two) S 21 562 19 0 -1 0 0 0 0 0 0 0 0 0 0 40 10 0 31415 199";
        let proc = parse_stat(sample).unwrap();
        assert_eq!((proc.session, proc.started, proc.live), (19, 31415, true));
        assert!(parse_stat("bad").is_none());
        assert_eq!(
            kb("Pss:   43 kB\nPss_Dirty: 11 kB", "Pss:"),
            Some(43 * 1024)
        );
        assert_eq!(vram("567, 19\n568, 1234\n", 567), Some(19 * 1024 * 1024));
        assert_eq!(
            vram("567, 19\n568, 1234\n567, 42\n", 567),
            Some(61 * 1024 * 1024)
        );
        assert_eq!(vram("568, 1234\n", 567), Some(0));
        assert_eq!(vram("567, [N/A]", 567), None);
    }

    #[test]
    fn drm_vram_deduplicates_clients_on_the_same_card() {
        let client = "drm-pdev: 0000:c3:00.0\ndrm-client-id: 57\ndrm-resident-vram: 420 KiB\n";
        let infos = [
            client.into(),
            client.into(),
            client.replace("c3", "c4"),
            "pos: 0".into(),
        ];
        assert_eq!(drm_vram(infos.into_iter()), Some(840 * 1024));
        assert_eq!(drm_vram(std::iter::empty()), None);
    }

    #[test]
    fn scopes_workers_to_this_library_and_rejects_stale_records() -> Result<()> {
        let a = tempfile::tempdir()?;
        let b = tempfile::tempdir()?;
        let code = "import time; time.sleep(60)";
        let first = launch(a.path(), code)?;
        let second = launch(b.path(), code)?;
        let active = workers(a.path(), || None).unwrap();
        assert_eq!(active.len(), 1);
        assert_eq!(active[0]["pid"], first.child.id());
        assert_eq!(active[0]["model"], "xl-sft");
        assert_eq!(active[0]["language_model"], "acestep-5Hz-lm-1.7B");
        assert!(active[0]["vram"].is_null());
        let path = first.root.path().join("worker.json");
        let mut stale: Record = serde_json::from_slice(&fs::read(&path)?)?;
        stale.started += 1;
        fs::write(path, serde_json::to_vec(&stale)?)?;
        assert!(
            workers(a.path(), || panic!("no GPU query for stale record"))
                .unwrap()
                .is_empty()
        );
        drop(first);
        second.check()?;
        assert_eq!(workers(b.path(), || None).unwrap().len(), 1);
        drop(second);
        assert!(workers(b.path(), || None).unwrap().is_empty());
        Ok(())
    }

    #[test]
    fn releases_stubborn_helpers_even_when_the_leader_has_already_exited() -> Result<()> {
        for early_exit in [false, true] {
            let root = tempfile::tempdir()?;
            let code = format!(
                r#"
import os,signal,time
if os.fork()==0:
    os.setpgrp()  # Flash's engine leads its own group inside the session.
    signal.signal(signal.SIGINT,signal.SIG_IGN)
    print(os.getpid())
    time.sleep(60)
elif {}:
    os._exit(0)
else:
    time.sleep(60)
"#,
                u8::from(early_exit)
            );
            let mut worker = launch(root.path(), &code)?;
            let mut line = String::new();
            BufReader::new(worker.stdout.take().unwrap()).read_line(&mut line)?;
            let helper = line.trim().parse::<u32>()?;
            let leader = worker.child.id();
            if early_exit {
                assert!(worker.wait_success()?);
                assert!(worker.check().is_err());
            }
            assert!(process(helper).is_some_and(|p| p.session == leader && p.live));
            let active = workers(root.path(), || {
                Some(format!("{leader}, 10\n{helper}, 20\n1, 80\n"))
            })
            .unwrap();
            assert_eq!(active.len(), 1);
            assert_eq!(active[0]["pid"], leader);
            let rows = active[0]["processes"].as_array().unwrap();
            assert_eq!(rows.len(), if early_exit { 1 } else { 2 });
            let synth = rows.iter().find(|p| p["pid"] == helper).unwrap();
            assert_eq!(synth["vram"], 20 * 1024 * 1024);
            assert!(synth["name"].as_str().unwrap().contains("python"));
            assert!(active[0]["ram"].as_u64().unwrap() > 0);
            assert_eq!(
                active[0]["vram"],
                (if early_exit { 20 } else { 30 }) * 1024 * 1024
            );
            drop(worker);
            assert!(process(leader).is_none());
            assert!(!process(helper).is_some_and(|p| p.live));
            assert!(workers(root.path(), || None).unwrap().is_empty());
        }
        Ok(())
    }
}
