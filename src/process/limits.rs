//! A local model and the desktop may share a service memory budget, even
//! though inference runs in a different process. Respect every ancestor.
use std::{env, ffi::OsStr, fs, os::unix::fs::FileTypeExt, path::Path, process::Command};

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub(crate) struct Budget {
    pub capacity: u64,
    pub available: u64,
}

// Leave spare capacity for playback, the next window and other applications.
// Reserve at least the current desktop working set, even on small systems.
pub(super) fn render_room(available: u64, resident: u64) -> u64 {
    available.saturating_sub(resident.max(available / 8))
}

// A scope owns just the inference process and its descendants. The kernel
// applies the hard budget even while a native driver is blocking progress.
// Never move a constrained service out of the limits set by its launcher.
fn can_scope() -> bool {
    let Some(runtime) = env::var_os("XDG_RUNTIME_DIR") else {
        return false;
    };
    if !Path::new(&runtime)
        .join("systemd/private")
        .metadata()
        .is_ok_and(|m| m.file_type().is_socket())
        || !crate::config::installed("systemd-run")
    {
        return false;
    }
    let Ok(membership) = fs::read_to_string("/proc/self/cgroup") else {
        return false;
    };
    let Some(relative) = group_path(&membership) else {
        return false;
    };
    if !relative
        .components()
        .any(|c| c.as_os_str().as_encoded_bytes().starts_with(b"user@"))
        || !relative
            .parent()
            .is_some_and(|p| p.extension().is_some_and(|e| e == "slice"))
    {
        return false;
    }
    let leaf = Path::new("/sys/fs/cgroup").join(relative);
    ["memory.high", "memory.max", "cpu.max"].iter().all(|file| {
        fs::read_to_string(leaf.join(file))
            .is_ok_and(|s| s.split_whitespace().next() == Some("max"))
    })
}

pub(super) fn command(program: &OsStr, bytes: u64) -> Command {
    if bytes == 0 || !can_scope() {
        return Command::new(program);
    }
    scoped(program, bytes)
}

fn scoped(program: &OsStr, bytes: u64) -> Command {
    let mut command = Command::new("systemd-run");
    command
        .args([
            "--user",
            "--scope",
            "--slice-inherit",
            "--quiet",
            "--collect",
            "--expand-environment=no",
            "--property=OOMPolicy=kill",
            "--property=MemorySwapMax=0",
        ])
        .arg(format!("--property=MemoryMax={bytes}"))
        .arg("--")
        .arg(program);
    command
}

fn group_path(membership: &str) -> Option<&Path> {
    let name = membership.lines().find_map(|s| s.strip_prefix("0::/"))?;
    let relative = Path::new(name);
    relative
        .components()
        .all(|c| matches!(c, std::path::Component::Normal(_)))
        .then_some(relative)
}

impl Budget {
    pub fn current() -> Option<Self> {
        let membership = fs::read_to_string("/proc/self/cgroup").ok()?;
        Self::read(Path::new("/sys/fs/cgroup"), &membership, |path| {
            fs::read_to_string(path).ok()
        })
    }

    fn read(root: &Path, membership: &str, read: impl Fn(&Path) -> Option<String>) -> Option<Self> {
        let relative = group_path(membership)?;
        let mut budget: Option<Self> = None;
        for part in relative.ancestors() {
            let dir = root.join(part);
            let bytes = |name: &str| read(&dir.join(name))?.trim().parse::<u64>().ok();
            // "max" denotes an unlimited controller. A soft limit throttles
            // the whole cgroup well before its hard limit can trigger OOM.
            let Some(limit) = bytes("memory.high")
                .into_iter()
                .chain(bytes("memory.max"))
                .min()
            else {
                continue;
            };
            let used = bytes("memory.current").unwrap_or(0);
            // Cold page cache is reclaimable. Counting all file reads as
            // resident weights would stall the queue after a hash check.
            let cold = read(&dir.join("memory.stat"))
                .and_then(|text| {
                    text.lines()
                        .find_map(|line| line.strip_prefix("inactive_file ")?.parse::<u64>().ok())
                })
                .unwrap_or(0);
            let free = limit.saturating_sub(used.saturating_sub(cold));
            let result = budget.get_or_insert(Self {
                capacity: limit,
                available: free,
            });
            result.capacity = result.capacity.min(limit);
            result.available = result.available.min(free);
        }
        budget
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn model_scope_preserves_the_command_and_bounds_the_group() {
        let program = OsStr::new("/a model/bin/renderer");
        let mut cmd = scoped(program, 3 << 30);
        cmd.arg("$HOME").arg("--devices");
        let args: Vec<_> = cmd.get_args().collect();
        assert!(args.contains(&OsStr::new("--property=MemoryMax=3221225472")));
        assert!(args.contains(&OsStr::new("--property=OOMPolicy=kill")));
        assert!(args.contains(&OsStr::new("--expand-environment=no")));
        assert!(args.ends_with(&[
            OsStr::new("--"),
            program,
            OsStr::new("$HOME"),
            OsStr::new("--devices")
        ]));
    }

    fn fixture(membership: &str, files: &[(&str, &str)]) -> Option<Budget> {
        let root = Path::new("/test");
        Budget::read(root, membership, |path| {
            let key = path.strip_prefix(root).unwrap();
            files
                .iter()
                .find(|(path, _)| key == Path::new(path))
                .map(|(_, data)| data.to_string())
        })
    }

    #[test]
    fn smaller_parent_headroom_wins_over_larger_machine() {
        let b = fixture(
            "0::/user/app\n",
            &[
                ("user/app/memory.high", "max\n"),
                ("user/app/memory.max", "1073741824"),
                ("user/app/memory.current", "150000000"),
                ("user/memory.high", "3221225472"),
                ("user/memory.max", "4294967296"),
                ("user/memory.current", "3000000000"),
                ("user/memory.stat", "anon 100\ninactive_file 1000000\n"),
            ],
        )
        .unwrap();
        assert_eq!(b.capacity, 1 << 30);
        assert_eq!(b.available, 222225472);
        assert_eq!(render_room(b.available, 300_000_000), 0);
    }

    #[test]
    fn service_high_limit_protects_the_desktop() {
        let b = fixture(
            "0::/app",
            &[
                ("app/memory.high", "805306368"),
                ("app/memory.max", "1073741824"),
                ("app/memory.current", "200000000"),
            ],
        )
        .unwrap();
        assert_eq!(b.capacity, 768 << 20);
        assert_eq!(render_room(b.available, 200_000_000), 405306368);
        assert_eq!(render_room(8 << 30, 200_000_000), 7 << 30);
        assert_eq!(
            fixture("0::/", &[("memory.max", "50"), ("memory.current", "60")])
                .unwrap()
                .available,
            0
        );
    }

    #[test]
    fn live_allowance_cannot_exceed_its_capacity() {
        if let Some(budget) = Budget::current() {
            assert!(budget.available <= budget.capacity);
        }
    }

    #[test]
    fn unavailable_controllers_do_not_invent_a_limit() {
        assert_eq!(
            fixture("0::/", &[("memory.high", "max"), ("memory.max", "max")]),
            None
        );
        assert_eq!(fixture("3:memory:/app", &[]), None);
        assert_eq!(fixture("0::/../../other", &[("memory.max", "5")]), None);
    }
}
