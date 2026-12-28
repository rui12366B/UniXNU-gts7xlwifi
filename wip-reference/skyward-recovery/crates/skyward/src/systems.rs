//! The second system's work for the pages, on a thread of its own so the
//! screen goes on while the boot partitions are written: the systems read,
//! a switch between them, and the second system removed, one task after
//! another, each ending with the systems read again.

use anyhow::{bail, Context, Result};
use skyward_block::mount;
use skyward_systems::{install, windows, Named, Other, Overview, State, Who};
use std::path::{Path, PathBuf};
use skyward_vab::Slot;
use std::os::fd::{AsRawFd, FromRawFd, OwnedFd, RawFd};
use std::sync::mpsc::{self, Receiver, Sender};
use std::thread::{self, JoinHandle};

pub enum Task {
    /// Read the systems.
    Read,
    /// Finish a switch cut off before, where there is one.
    Resume,
    /// Have this system start next.
    Switch(Who),
    /// Have the system a request in misc names start next: the installed
    /// one by a word, the second by its id.
    SwitchNamed(String),
    /// Remove the second system.
    Remove,
}

pub enum Event {
    /// A switch cut off before was finished: this system starts next.
    Resumed(Who),
    /// A switch cut off before could not be finished, and why.
    NotResumed(String),
    /// A switch went through: this system starts next.
    Switched(Who),
    /// The task failed, and why.
    Failed(String),
    /// The systems as read once the task ended, or why they could not be;
    /// every task ends with them.
    Read(Result<Overview, String>),
}

/// The slot the bootloader starts next, as the phone's boot control holds
/// it.
pub fn next_slot() -> Result<Slot> {
    let (binder, hardware) = (skyward_binder::driver::Binder::open()?, skyward_binder::driver::Binder::hardware()?);
    let control = skyward_vab::boot::BootControl::open(&binder, &hardware)?;
    Ok(control.slots()?.active)
}

/// The systems as they are now: the installed one named by its build's
/// properties, its version by `version_prop`, and whether its vendor_boot
/// or dtbo in the slot that starts next changed since the second system
/// was installed.
fn read(kind: &Kind) -> Result<Overview> {
    let version_prop = match kind {
        Kind::AB(prop) => prop,
        Kind::Windows(cfg) => return windows_read(cfg),
    };
    let current = skyward_vab::current_slot()?.context("not an A/B phone")?;
    let props = skyward_info::installed_props(current)?;
    let state = install::state()?;
    let changed = match state.system {
        Some(_) => install::changed(&state, next_slot()?)?,
        None => false,
    };
    Ok(install::overview(&state, skyward_systems::installed_name(&props, version_prop), changed))
}

/// Which second system the phone holds: one installed into the data
/// partition beside Android, on an A/B phone; or Windows, on a phone whose
/// one boot partition starts Android or Windows.
#[derive(Clone)]
pub enum Kind {
    /// The installed system's version is named by this build property.
    AB(String),
    Windows(skyward_config::Windows),
}

/// Where the EFI system partition is mounted while Windows' work reads
/// and writes its folder.
const ESP_AT: &str = "/skyward/esp";

/// Run `work` with the EFI system partition mounted, and unmount it after.
fn with_esp<T>(cfg: &skyward_config::Windows, work: impl FnOnce(&windows::Places) -> Result<T>) -> Result<T> {
    let by_name = Path::new(skyward_block::BY_NAME);
    let esp = by_name.join(&cfg.esp);
    let at = Path::new(ESP_AT);
    std::fs::create_dir_all(at).with_context(|| format!("make {ESP_AT}"))?;
    if !mount::is_mount_point(at)? {
        mount::mount(&esp, at, "vfat", &["rw".into(), "noatime".into()]).context("mount the EFI system partition")?;
    }
    let folder: PathBuf = at.join(&cfg.folder);
    let boot = by_name.join(&cfg.boot);
    let done = match folder.is_dir() {
        true => work(&windows::Places { boot: &boot, folder: &folder }),
        false => Err(anyhow::anyhow!("the EFI system partition has no folder {}", cfg.folder)),
    };
    let unmounted = mount::umount(at);
    let value = done?;
    unmounted?;
    Ok(value)
}

/// Android and Windows as the pages show them.
fn windows_read(cfg: &skyward_config::Windows) -> Result<Overview> {
    let status = with_esp(cfg, windows::read)?;
    let version = match (&status.windows, status.switching) {
        (_, Some(_)) => "上次切换未完成 · A switch is unfinished".to_string(),
        (Some((_, sum)), None) => format!("UEFI {sum}"),
        (None, None) => format!("{}/{} 不存在 · missing", cfg.folder, windows::WINDOWS),
    };
    Ok(Overview {
        installed: Named { name: "Android".into(), version: Some(if status.android_saved { "已备份启动镜像 · boot image saved" } else { "启动镜像未备份 · boot image not saved yet" }.into()) },
        other: Some(Other { id: windows::ID.into(), name: cfg.name.clone(), version, size: status.windows.map_or(0, |w| w.0) }),
        other_starts: status.starts == Who::Other,
        changed: false,
    })
}

/// The system whose boot set is in the boot partitions.
fn starting(state: &State) -> Who {
    match state.occupied {
        Some(_) => Who::Other,
        None => Who::Installed,
    }
}

/// Finish a switch cut off before, where there was one, and say which
/// system starts next then.
fn resume(kind: &Kind) -> Result<Option<Who>> {
    if let Kind::Windows(cfg) = kind {
        return with_esp(cfg, windows::resume);
    }
    Ok(match install::resume()? {
        true => Some(starting(&install::state()?)),
        false => None,
    })
}

/// Have `to` start next, once a switch cut off before is finished; a
/// system that starts already is left as it is.
fn switch(kind: &Kind, to: Who) -> Result<()> {
    if let Kind::Windows(cfg) = kind {
        return with_esp(cfg, |places| {
            windows::resume(places)?;
            windows::switch(places, to)
        });
    }
    install::resume()?;
    if starting(&install::state()?) == to {
        return Ok(());
    }
    install::switch_to(next_slot()?, to)
}

/// What a switch tells: the system it went to, or why it did not go.
fn switched(done: Result<Who>) -> Event {
    match done {
        Ok(to) => Event::Switched(to),
        Err(e) => Event::Failed(format!("{e:#}")),
    }
}

/// The system a request in misc names.
fn named(kind: &Kind, name: &str) -> Result<Who> {
    if let Kind::Windows(_) = kind {
        return match name {
            "installed" | "android" => Ok(Who::Installed),
            windows::ID => Ok(Who::Other),
            _ => bail!("no system named {name:?} is installed"),
        };
    }
    Who::named(name, &install::state()?).with_context(|| format!("no system named {name:?} is installed"))
}

/// The work on the systems, from a thread of its own.
pub struct Worker {
    tasks: Sender<Task>,
    events: Receiver<Event>,
    /// Readable while events wait.
    wake: OwnedFd,
    /// The tasks sent and not yet ended.
    pending: usize,
    thread: Option<JoinHandle<()>>,
}

impl Worker {
    /// Start the thread; `version_prop` is the build property naming the
    /// installed system's version, as the phone's configuration says.
    pub fn start(kind: Kind) -> Result<Worker> {
        let mut fds = [0; 2];
        if unsafe { libc::pipe2(fds.as_mut_ptr(), libc::O_CLOEXEC | libc::O_NONBLOCK) } != 0 {
            return Err(std::io::Error::last_os_error()).context("make the systems' wake pipe");
        }
        let (wake, signal) = unsafe { (OwnedFd::from_raw_fd(fds[0]), OwnedFd::from_raw_fd(fds[1])) };
        let (tasks, todo) = mpsc::channel::<Task>();
        let (tx, events) = mpsc::channel();
        let thread = thread::Builder::new()
            .name("systems".into())
            .spawn(move || {
                let tell = |event: Event| {
                    // The screen only stops listening once it has let the
                    // worker go.
                    let _ = tx.send(event);
                    unsafe { libc::write(signal.as_raw_fd(), [1u8].as_ptr().cast(), 1) };
                };
                for task in todo {
                    let told = match task {
                        Task::Read => None,
                        Task::Resume => match resume(&kind) {
                            Ok(resumed) => resumed.map(Event::Resumed),
                            Err(e) => Some(Event::NotResumed(format!("{e:#}"))),
                        },
                        Task::Switch(to) => Some(switched(switch(&kind, to).map(|()| to))),
                        Task::SwitchNamed(name) => Some(switched(named(&kind, &name).and_then(|to| switch(&kind, to).map(|()| to)))),
                        Task::Remove => match &kind {
                            Kind::AB(_) => install::remove().err().map(|e| Event::Failed(format!("{e:#}"))),
                            Kind::Windows(_) => Some(Event::Failed("Windows 不能在这里删除 · Windows is not removed here".into())),
                        },
                    };
                    if let Some(event) = told {
                        tell(event);
                    }
                    tell(Event::Read(read(&kind).map_err(|e| format!("{e:#}"))));
                }
            })
            .context("start the systems' worker")?;
        Ok(Worker { tasks, events, wake, pending: 0, thread: Some(thread) })
    }

    pub fn send(&mut self, task: Task) {
        self.tasks.send(task).expect("the systems' worker takes tasks while the screen holds it");
        self.pending += 1;
    }

    pub fn fd(&self) -> RawFd {
        self.wake.as_raw_fd()
    }

    /// Whether a task is under way or waiting.
    pub fn busy(&self) -> bool {
        self.pending > 0
    }

    /// The events since the last call.
    pub fn events(&mut self) -> Vec<Event> {
        let mut drain = [0u8; 64];
        while unsafe { libc::read(self.wake.as_raw_fd(), drain.as_mut_ptr().cast(), drain.len()) } > 0 {}
        let events: Vec<Event> = self.events.try_iter().collect();
        self.pending -= events.iter().filter(|e| matches!(e, Event::Read(_))).count();
        events
    }
}

impl Drop for Worker {
    /// The thread ends once it has no more tasks to take.
    fn drop(&mut self) {
        let (tasks, _) = mpsc::channel();
        drop(std::mem::replace(&mut self.tasks, tasks));
        if let Some(thread) = self.thread.take() {
            thread.join().expect("the systems' worker does not panic");
        }
    }
}
