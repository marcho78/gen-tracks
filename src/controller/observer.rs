//! Only a window sharing its library with another renderer needs a watcher.
//! The owner signals after committing changes. Close also wakes us if it dies
//! without publishing a final event. SQLite remains the source of truth.
use super::Message;
use anyhow::Result;
use rustix::fs::inotify::{self, CreateFlags, ReadFlags, WatchFlags};
use std::{
    fs::File,
    mem::MaybeUninit,
    os::fd::OwnedFd,
    path::Path,
    sync::{
        Arc,
        atomic::{AtomicBool, Ordering},
        mpsc::Sender,
    },
    thread,
};

pub(super) struct Observer {
    fd: Arc<OwnedFd>,
    watch: i32,
    pending: Arc<AtomicBool>,
    handle: Option<thread::JoinHandle<()>>,
    pub requested: bool,
}

impl Observer {
    pub fn new(dir: &Path, sender: Sender<Message>) -> Result<Self> {
        let path = dir.join("render.lock");
        let lock = File::options().read(true).write(true).open(&path)?;
        let fd = Arc::new(inotify::init(CreateFlags::CLOEXEC)?);
        let watch = inotify::add_watch(
            &*fd,
            &path,
            WatchFlags::MODIFY | WatchFlags::ATTRIB | WatchFlags::CLOSE_WRITE,
        )?;
        let pending = Arc::new(AtomicBool::new(false));
        let reader = fd.clone();
        let flag = pending.clone();
        let handle = thread::Builder::new()
            .name("queue-observer".into())
            .spawn(move || {
                let result = observe(&reader, lock, &flag, &sender);
                let _ = sender.send(Message::OwnerStopped(result));
            })?;
        Ok(Self {
            fd,
            watch,
            pending,
            handle: Some(handle),
            requested: false,
        })
    }

    pub fn acknowledge(&self) {
        self.pending.store(false, Ordering::Release);
    }
}

impl Drop for Observer {
    fn drop(&mut self) {
        // IN_IGNORED wakes a blocking read even if the renderer is idle.
        let _ = inotify::remove_watch(&*self.fd, self.watch);
        if let Some(handle) = self.handle.take() {
            let _ = handle.join();
        }
    }
}

fn observe(fd: &OwnedFd, lock: File, pending: &AtomicBool, sender: &Sender<Message>) -> Result<()> {
    let mut buffer = [MaybeUninit::uninit(); 4096];
    let mut reader = inotify::Reader::new(fd, &mut buffer);
    loop {
        // Subscribe before checking ownership to cover a concurrent exit.
        // Retain one descriptor so failed checks never signal CLOSE_WRITE.
        match lock.try_lock() {
            Ok(()) => {
                lock.unlock()?;
                return Ok(());
            }
            Err(std::fs::TryLockError::WouldBlock) => {}
            Err(std::fs::TryLockError::Error(e)) => return Err(e.into()),
        }
        if !pending.swap(true, Ordering::AcqRel) && sender.send(Message::QueueChanged).is_err() {
            return Ok(());
        }
        loop {
            let flags = match reader.next() {
                Ok(event) => event.events(),
                Err(rustix::io::Errno::INTR) => continue,
                Err(e) => return Err(e.into()),
            };
            if flags.intersects(ReadFlags::IGNORED | ReadFlags::UNMOUNT) {
                return Ok(());
            }
            if reader.is_buffer_empty() {
                break;
            }
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::{sync::mpsc, time::Duration};

    #[test]
    fn progress_and_exit_are_observed_even_when_a_contender_closes() -> Result<()> {
        let root = tempfile::tempdir()?;
        let path = root.path().join("render.lock");
        let owner = File::create(&path)?;
        owner.lock()?;
        let (tx, rx) = mpsc::channel();
        let watch = Observer::new(root.path(), tx)?;
        let next = || rx.recv_timeout(Duration::from_secs(2));
        assert!(matches!(next()?, Message::QueueChanged));
        watch.acknowledge();
        owner.set_modified(std::time::SystemTime::now())?;
        assert!(matches!(next()?, Message::QueueChanged));
        watch.acknowledge();
        drop(File::options().write(true).open(path)?);
        assert!(matches!(next()?, Message::QueueChanged));
        drop(owner);
        assert!(matches!(next()?, Message::OwnerStopped(Ok(()))));
        Ok(())
    }

    #[test]
    fn closing_an_observer_does_not_wait_for_or_release_the_renderer() -> Result<()> {
        let root = tempfile::tempdir()?;
        let path = root.path().join("render.lock");
        let owner = File::create(&path)?;
        owner.lock()?;
        let (tx, rx) = mpsc::channel();
        let watch = Observer::new(root.path(), tx)?;
        assert!(matches!(
            rx.recv_timeout(Duration::from_secs(2))?,
            Message::QueueChanged
        ));
        drop(watch);
        assert!(matches!(
            File::open(path)?.try_lock(),
            Err(std::fs::TryLockError::WouldBlock)
        ));
        Ok(())
    }
}
