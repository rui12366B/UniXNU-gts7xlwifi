//! Windows beside Android, on a phone without A/B slots: one boot partition
//! starts either. Windows' boot image, the UEFI firmware packed as a boot
//! image, is kept in a folder of the EFI system partition, and Android's
//! is saved beside it, whole, before Windows' is written over it. A switch
//! names its target in the folder before it writes the partition and takes
//! the name away once the partition reads back as written, so a switch cut
//! off part way is finished when the recovery next starts, from images
//! that were never touched by it.

use crate::Who;
use anyhow::{bail, ensure, Context, Result};
use sha2::{Digest, Sha256};
use std::fs::{self, File, OpenOptions};
use std::io::{ErrorKind, Read, Seek, SeekFrom, Write};
use std::path::{Path, PathBuf};

/// The id the pages know Windows by.
pub const ID: &str = "windows";
/// Windows' boot image, in the folder.
pub const WINDOWS: &str = "windows.img";
/// Android's boot image as last saved, and the SHA-256 of it, written
/// after it, so a save cut off part way never counts.
pub const ANDROID: &str = "android.img";
pub const ANDROID_SUM: &str = "android.img.sha256";
/// The system a switch under way goes to.
pub const SWITCHING: &str = "switching";
/// Every boot image starts with it.
const MAGIC: &[u8; 8] = b"ANDROID!";

/// Where a switch reads and writes: the boot partition, and the folder.
pub struct Places<'a> {
    pub boot: &'a Path,
    pub folder: &'a Path,
}

impl Places<'_> {
    fn file(&self, name: &str) -> PathBuf {
        self.folder.join(name)
    }
}

/// How the systems stand.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Status {
    /// Windows' boot image: its bytes and the start of its SHA-256 in hex,
    /// where the folder holds one.
    pub windows: Option<(u64, String)>,
    /// The system whose boot image is in the boot partition.
    pub starts: Who,
    /// Android's boot image is saved, and checks.
    pub android_saved: bool,
    /// A switch begun and not yet done, and where to.
    pub switching: Option<Who>,
}

fn name(who: Who) -> &'static str {
    match who {
        Who::Installed => "android",
        Who::Other => ID,
    }
}

fn hex(bytes: &[u8]) -> String {
    bytes.iter().map(|b| format!("{b:02x}")).collect()
}

fn sha256(bytes: &[u8]) -> String {
    hex(&Sha256::digest(bytes))
}

/// The file `path`, or none where it is not there.
fn read_optional(path: &Path) -> Result<Option<Vec<u8>>> {
    match fs::read(path) {
        Ok(bytes) => Ok(Some(bytes)),
        Err(e) if e.kind() == ErrorKind::NotFound => Ok(None),
        Err(e) => Err(e).with_context(|| format!("read {}", path.display())),
    }
}

/// The whole partition at `boot`.
fn read_partition(boot: &Path) -> Result<Vec<u8>> {
    let mut f = File::open(boot).with_context(|| format!("open {}", boot.display()))?;
    let mut bytes = Vec::new();
    f.read_to_end(&mut bytes).with_context(|| format!("read {}", boot.display()))?;
    // A block device reads to its end as a file does; its size is where a
    // seek to the end lands.
    let size = f.seek(SeekFrom::End(0)).with_context(|| format!("size {}", boot.display()))?;
    ensure!(bytes.len() as u64 == size, "read {} bytes of {}'s {size}", bytes.len(), boot.display());
    Ok(bytes)
}

/// Whether the partition `part` holds `image`: the image, then zeros to
/// the partition's end.
fn holds(part: &[u8], image: &[u8]) -> bool {
    part.len() >= image.len() && part[..image.len()] == *image && part[image.len()..].iter().all(|&b| b == 0)
}

/// Windows' boot image, checked to be one that fits the partition of
/// `size` bytes.
fn windows_image(places: &Places, size: u64) -> Result<Vec<u8>> {
    let path = places.file(WINDOWS);
    let image = read_optional(&path)?.with_context(|| format!("Windows' boot image is not at {}", path.display()))?;
    check_image(&image, size).with_context(|| format!("check {}", path.display()))?;
    Ok(image)
}

fn check_image(image: &[u8], size: u64) -> Result<()> {
    ensure!(image.starts_with(MAGIC), "not a boot image");
    ensure!(image.len() as u64 <= size, "{} bytes do not fit the boot partition's {size}", image.len());
    Ok(())
}

/// Android's boot image as saved, where it is saved whole and checks.
fn android_image(places: &Places) -> Result<Option<Vec<u8>>> {
    let (Some(image), Some(sum)) = (read_optional(&places.file(ANDROID))?, read_optional(&places.file(ANDROID_SUM))?) else {
        return Ok(None);
    };
    let sum = String::from_utf8_lossy(&sum);
    Ok((sum.split_whitespace().next() == Some(sha256(&image).as_str()) && image.starts_with(MAGIC)).then_some(image))
}

/// Write `bytes` into `path` whole or not at all: beside it, synced, put in
/// its place.
fn put(folder: &Path, file: &str, bytes: &[u8]) -> Result<()> {
    let path = folder.join(file);
    let tmp = folder.join(format!("{file}.new"));
    let mut f = OpenOptions::new().write(true).create(true).truncate(true).open(&tmp).with_context(|| format!("open {}", tmp.display()))?;
    f.write_all(bytes).with_context(|| format!("write {}", tmp.display()))?;
    f.sync_all().with_context(|| format!("sync {}", tmp.display()))?;
    drop(f);
    ensure!(fs::read(&tmp).with_context(|| format!("read back {}", tmp.display()))? == bytes, "{} did not read back as written", tmp.display());
    fs::rename(&tmp, &path).with_context(|| format!("put {} in place of {}", tmp.display(), path.display()))?;
    sync_folder(folder)
}

fn sync_folder(folder: &Path) -> Result<()> {
    File::open(folder).and_then(|d| d.sync_all()).with_context(|| format!("sync {}", folder.display()))
}

fn remove(folder: &Path, file: &str) -> Result<()> {
    let path = folder.join(file);
    match fs::remove_file(&path) {
        Ok(()) => sync_folder(folder),
        Err(e) if e.kind() == ErrorKind::NotFound => Ok(()),
        Err(e) => Err(e).with_context(|| format!("remove {}", path.display())),
    }
}

/// Write `image` into the boot partition, zeros after it to the
/// partition's end, and read it back.
fn write_partition(boot: &Path, image: &[u8], size: u64) -> Result<()> {
    let mut whole = image.to_vec();
    whole.resize(size as usize, 0);
    let mut f = OpenOptions::new().write(true).open(boot).with_context(|| format!("open {} to write", boot.display()))?;
    f.write_all(&whole).with_context(|| format!("write {}", boot.display()))?;
    f.sync_all().with_context(|| format!("sync {}", boot.display()))?;
    drop(f);
    ensure!(read_partition(boot)? == whole, "{} did not read back as written", boot.display());
    Ok(())
}

/// How the systems stand now.
pub fn read(places: &Places) -> Result<Status> {
    let part = read_partition(places.boot)?;
    let windows = read_optional(&places.file(WINDOWS))?;
    let starts = match &windows {
        Some(image) if holds(&part, image) => Who::Other,
        _ => Who::Installed,
    };
    let switching = match read_optional(&places.file(SWITCHING))? {
        None => None,
        Some(text) => Some(target(&text)?),
    };
    Ok(Status {
        windows: windows.map(|w| (w.len() as u64, sha256(&w)[..8].to_string())),
        starts,
        android_saved: android_image(places)?.is_some(),
        switching,
    })
}

fn target(text: &[u8]) -> Result<Who> {
    match String::from_utf8_lossy(text).trim() {
        "android" => Ok(Who::Installed),
        ID => Ok(Who::Other),
        other => bail!("a switch to {other:?}, which is neither Android nor Windows"),
    }
}

/// Have `to` start next; a system that starts already is left as it is.
/// Android's boot image is saved first while it is the one in the
/// partition, so going back always finds the one it left.
pub fn switch(places: &Places, to: Who) -> Result<()> {
    ensure!(read_optional(&places.file(SWITCHING))?.is_none(), "a switch begun before is not done yet");
    let part = read_partition(places.boot)?;
    let size = part.len() as u64;
    // Both images are checked before anything is written.
    let windows = windows_image(places, size)?;
    if holds(&part, &windows) == (to == Who::Other) {
        return Ok(());
    }
    let image = match to {
        Who::Other => {
            ensure!(part.starts_with(MAGIC), "the boot partition holds no boot image to save as Android's");
            put(places.folder, ANDROID, &part).context("save Android's boot image")?;
            put(places.folder, ANDROID_SUM, format!("{}  {ANDROID}\n", sha256(&part)).as_bytes())?;
            windows
        }
        Who::Installed => android_image(places)?.context("Android's boot image was never saved whole, so there is none to go back to")?,
    };
    put(places.folder, SWITCHING, name(to).as_bytes())?;
    write_partition(places.boot, &image, size).with_context(|| format!("write {}'s boot image", name(to)))?;
    remove(places.folder, SWITCHING)
}

/// Finish a switch cut off before, where there was one, and say where to.
pub fn resume(places: &Places) -> Result<Option<Who>> {
    let Some(text) = read_optional(&places.file(SWITCHING))? else {
        return Ok(None);
    };
    let to = target(&text)?;
    let size = read_partition(places.boot)?.len() as u64;
    let image = match to {
        Who::Other => windows_image(places, size)?,
        Who::Installed => android_image(places)?.context("Android's saved boot image does not check")?,
    };
    write_partition(places.boot, &image, size)?;
    remove(places.folder, SWITCHING)?;
    Ok(Some(to))
}

#[cfg(test)]
mod tests {
    use super::*;

    const SIZE: usize = 8192;

    struct Bench {
        _dir: tempfile::TempDir,
        boot: PathBuf,
        folder: PathBuf,
    }

    impl Bench {
        fn places(&self) -> Places<'_> {
            Places { boot: &self.boot, folder: &self.folder }
        }
        fn boot(&self) -> Vec<u8> {
            fs::read(&self.boot).unwrap()
        }
    }

    fn image(fill: u8, len: usize) -> Vec<u8> {
        let mut v = MAGIC.to_vec();
        v.resize(len, fill);
        v
    }

    /// Android's boot image in the partition, Windows' in the folder.
    fn bench() -> Bench {
        let dir = tempfile::tempdir().unwrap();
        let boot = dir.path().join("boot");
        let folder = dir.path().join("S7P-DUALBOOT");
        fs::create_dir(&folder).unwrap();
        fs::write(&boot, image(0xa1, SIZE)).unwrap();
        fs::write(folder.join(WINDOWS), image(0x5a, 4096)).unwrap();
        Bench { _dir: dir, boot, folder }
    }

    fn windows_whole() -> Vec<u8> {
        let mut v = image(0x5a, 4096);
        v.resize(SIZE, 0);
        v
    }

    #[test]
    fn switching_there_and_back_puts_each_boot_image_in_place() {
        let b = bench();
        let s = read(&b.places()).unwrap();
        assert_eq!((s.starts, s.android_saved, s.switching), (Who::Installed, false, None));
        assert_eq!(s.windows.as_ref().map(|w| w.0), Some(4096));
        switch(&b.places(), Who::Other).unwrap();
        assert_eq!(b.boot(), windows_whole(), "Windows' image, zeros to the partition's end");
        let s = read(&b.places()).unwrap();
        assert_eq!((s.starts, s.android_saved, s.switching), (Who::Other, true, None));
        switch(&b.places(), Who::Other).unwrap();
        switch(&b.places(), Who::Installed).unwrap();
        assert_eq!(b.boot(), image(0xa1, SIZE));
        assert_eq!(read(&b.places()).unwrap().starts, Who::Installed);
    }

    #[test]
    fn an_updated_android_is_saved_again_on_the_next_switch() {
        let b = bench();
        switch(&b.places(), Who::Other).unwrap();
        switch(&b.places(), Who::Installed).unwrap();
        // The system updated its own boot image meanwhile.
        fs::write(&b.boot, image(0xa2, SIZE)).unwrap();
        switch(&b.places(), Who::Other).unwrap();
        switch(&b.places(), Who::Installed).unwrap();
        assert_eq!(b.boot(), image(0xa2, SIZE));
    }

    #[test]
    fn nothing_is_written_without_windows_image_or_a_whole_android_save() {
        let b = bench();
        fs::remove_file(b.folder.join(WINDOWS)).unwrap();
        assert!(switch(&b.places(), Who::Other).is_err());
        assert_eq!(b.boot(), image(0xa1, SIZE));
        let b = bench();
        fs::write(b.folder.join(WINDOWS), image(0x5a, SIZE + 1)).unwrap();
        assert!(switch(&b.places(), Who::Other).is_err(), "too large for the partition");
        let b = bench();
        switch(&b.places(), Who::Other).unwrap();
        fs::write(b.folder.join(ANDROID_SUM), format!("{}  {ANDROID}\n", "0".repeat(64))).unwrap();
        assert!(switch(&b.places(), Who::Installed).is_err(), "a save that does not check");
        assert_eq!(b.boot(), windows_whole());
        assert_eq!(read(&b.places()).unwrap().switching, None, "nothing begun");
    }

    #[test]
    fn a_partition_without_a_boot_image_is_never_saved_as_android() {
        let b = bench();
        fs::write(&b.boot, vec![0u8; SIZE]).unwrap();
        assert!(switch(&b.places(), Who::Other).is_err());
        assert!(!b.folder.join(ANDROID).exists());
    }

    #[test]
    fn a_switch_cut_off_is_finished_from_the_untouched_images() {
        let b = bench();
        // Cut off half way through writing Windows' image.
        switch(&b.places(), Who::Other).unwrap();
        switch(&b.places(), Who::Installed).unwrap();
        fs::write(b.folder.join(SWITCHING), ID).unwrap();
        fs::write(&b.boot, [image(0x5a, 4096), vec![0xa1; SIZE - 4096]].concat()).unwrap();
        assert_eq!(read(&b.places()).unwrap().switching, Some(Who::Other));
        assert!(switch(&b.places(), Who::Installed).is_err(), "a switch waits for the one cut off");
        assert_eq!(resume(&b.places()).unwrap(), Some(Who::Other));
        assert_eq!(b.boot(), windows_whole());
        assert_eq!(resume(&b.places()).unwrap(), None, "nothing left to finish");
        // And half way back.
        fs::write(b.folder.join(SWITCHING), "android").unwrap();
        fs::write(&b.boot, vec![0xff; SIZE]).unwrap();
        assert_eq!(resume(&b.places()).unwrap(), Some(Who::Installed));
        assert_eq!(b.boot(), image(0xa1, SIZE));
    }
}
