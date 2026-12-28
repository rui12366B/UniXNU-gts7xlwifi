//! SM-T970 bring-up: the iPadOS (UniXNU) boot log that BootLog.c keeps in
//! the last 8192 blocks of winre, decoded as read-boot-log.py does. Only
//! read, never written.
#![cfg_attr(not(target_os = "android"), allow(dead_code))]

use anyhow::{bail, ensure, Context, Result};
use std::fmt::Write as _;
use std::path::{Path, PathBuf};

const BLOCK: usize = 4096;
const WINDOW_BLOCKS: u64 = 8192;
const MAGIC: &[u8] = b"SHLOG001";
const PARTITION: &str = "/dev/block/by-name/winre";
/// Where the decoded text and the raw window are left for `adb pull`.
pub const OUT: &str = "/tmp/skyward/ipados-log";
/// Rows the summary at the top of the page shows, the newest of each.
const SUMMARY: &[&str] = &["[sensors]", "[gpu unstick]", "[t970 pen]", "[t970 camera c5]", "[dwc3]", "[qud]", "MEM "];
/// The editor page takes at most this much; the newest slots come first.
const REPORT_MAX: usize = 1_900_000;

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Header {
    pub version: u32,
    pub boot_id: u64,
    pub first_lba: u64,
    pub msg_first: u32,
    pub msg_blocks: u32,
    pub slot_first: u32,
    pub slot_blocks: u32,
    pub slot_count: u32,
    pub slots_written: u32,
    pub uptime_s: u32,
    pub rounds: u32,
    pub write_errors: u32,
    pub state: u32,
    pub tag: String,
}

fn u32_at(d: &[u8], at: usize) -> u32 {
    u32::from_le_bytes(d[at..at + 4].try_into().unwrap())
}

fn u64_at(d: &[u8], at: usize) -> u64 {
    u64::from_le_bytes(d[at..at + 8].try_into().unwrap())
}

/// Text up to the first NUL, bytes taken as Latin-1 so nothing is lost.
fn text(raw: &[u8]) -> String {
    let end = raw.iter().position(|b| *b == 0).unwrap_or(raw.len());
    raw[..end].iter().map(|b| *b as char).filter(|c| *c == '\n' || *c == '\t' || !c.is_control()).collect()
}

pub fn header(d: &[u8]) -> Result<Header> {
    ensure!(d.len() >= BLOCK * 40 && &d[..8] == MAGIC, "no iPadOS boot log in the window (nothing was written there)");
    Ok(Header {
        version: u32_at(d, 8),
        boot_id: u64_at(d, 16),
        first_lba: u64_at(d, 24),
        msg_first: u32_at(d, 36),
        msg_blocks: u32_at(d, 40),
        slot_first: u32_at(d, 48),
        slot_blocks: u32_at(d, 52),
        slot_count: u32_at(d, 56),
        slots_written: u32_at(d, 60),
        uptime_s: u32_at(d, 64),
        rounds: u32_at(d, 68),
        write_errors: u32_at(d, 72),
        state: u32_at(d, 84),
        tag: text(&d[88..120]),
    })
}

fn section(d: &[u8], first: u64, blocks: u64) -> &[u8] {
    let start = (first as usize).saturating_mul(BLOCK).min(d.len());
    let end = start.saturating_add((blocks as usize).saturating_mul(BLOCK)).min(d.len());
    &d[start..end]
}

fn slot(d: &[u8], h: &Header, index: u32) -> String {
    text(section(d, h.slot_first as u64 + index as u64 * h.slot_blocks as u64, h.slot_blocks as u64))
}

/// The slot indices written, newest first.
fn newest_first(h: &Header) -> Vec<u32> {
    if h.slot_count == 0 {
        return Vec::new();
    }
    let n = h.slots_written.min(h.slot_count);
    (0..n).map(|k| (h.slots_written - 1 - k) % h.slot_count).collect()
}

/// The page shown: a summary, then the slots newest first, then the
/// kernel message buffer, cut to what the editor takes.
pub fn report(d: &[u8], read_at: Option<u64>) -> Result<(Header, String)> {
    let h = header(d)?;
    let mut out = String::new();
    let _ = writeln!(out, "iPadOS boot log  {}  boot {:016x}", if h.tag.is_empty() { "-" } else { &h.tag }, h.boot_id);
    let _ = writeln!(
        out,
        "uptime {}s  rounds {}  slots {}/{}  errors {}  state {}  version {}",
        h.uptime_s, h.rounds, h.slots_written, h.slot_count, h.write_errors, h.state, h.version
    );
    if let Some(at) = read_at {
        if at != h.first_lba {
            let _ = writeln!(out, "WARNING: header names LBA {} but the window was read at {}; the log window moved", h.first_lba, at);
        }
    }
    let rows = summary(d, &h);
    if !rows.is_empty() {
        let _ = writeln!(out, "\n----- summary (newest of each) -----");
        for (slot, line) in rows {
            let _ = writeln!(out, "{line}    (slot {slot})");
        }
    }
    let _ = writeln!(out, "\nFiles: {OUT} (adb pull)\n");
    for index in newest_first(&h) {
        let body = slot(d, &h, index);
        if body.trim().is_empty() {
            continue;
        }
        let piece = format!("===== slot {index} =====\n{body}\n");
        if out.len() + piece.len() > REPORT_MAX {
            out.push_str("===== older slots left out; see slots.txt =====\n");
            return Ok((h, out));
        }
        out.push_str(&piece);
    }
    let msgbuf = text(section(d, h.msg_first as u64, h.msg_blocks as u64));
    if !msgbuf.trim().is_empty() {
        let room = REPORT_MAX.saturating_sub(out.len() + 64);
        let tail = if msgbuf.len() > room {
            let mut at = msgbuf.len() - room;
            while !msgbuf.is_char_boundary(at) {
                at += 1;
            }
            &msgbuf[at..]
        } else {
            &msgbuf[..]
        };
        let _ = write!(out, "===== kernel message buffer =====\n{tail}\n");
    }
    Ok((h, out))
}

/// For each SUMMARY tag, the first line starting with it in the newest slot
/// that has one.
fn summary(d: &[u8], h: &Header) -> Vec<(u32, String)> {
    let mut found: Vec<Option<(u32, String)>> = vec![None; SUMMARY.len()];
    for index in newest_first(h) {
        if found.iter().all(Option::is_some) {
            break;
        }
        let body = slot(d, h, index);
        for (i, tag) in SUMMARY.iter().enumerate() {
            if found[i].is_some() {
                continue;
            }
            if let Some(line) = body.lines().map(str::trim_start).find(|l| l.starts_with(tag)) {
                let line: String = line.chars().take(200).collect();
                found[i] = Some((index, line));
            }
        }
    }
    found.into_iter().flatten().collect()
}

/// The window's place: its partition's size and absolute start, from sysfs.
fn window(partition: &Path) -> Result<(u64, u64)> {
    let real = std::fs::canonicalize(partition).with_context(|| format!("find {}", partition.display()))?;
    let name = real.file_name().context("partition name")?.to_string_lossy().into_owned();
    let sys = PathBuf::from("/sys/class/block").join(&name);
    let read = |file: &str| -> Result<u64> {
        let path = sys.join(file);
        let raw = std::fs::read_to_string(&path).with_context(|| format!("read {}", path.display()))?;
        raw.trim().parse().with_context(|| format!("parse {}", path.display()))
    };
    // sysfs counts 512-byte sectors.
    let (size, start) = (read("size")? * 512 / BLOCK as u64, read("start")? * 512 / BLOCK as u64);
    if size < WINDOW_BLOCKS {
        bail!("{name} holds {size} blocks, fewer than the {WINDOW_BLOCKS}-block log window");
    }
    Ok((size - WINDOW_BLOCKS, start))
}

/// Read the window off winre, leave its raw bytes and the decoded text in
/// [`OUT`], and give the decoded page's path and bytes.
pub fn read() -> Result<(String, Vec<u8>)> {
    use std::os::unix::fs::FileExt;
    let partition = Path::new(PARTITION);
    let (skip, start) = window(partition)?;
    let file = std::fs::File::open(partition).with_context(|| format!("open {PARTITION}"))?;
    let mut d = vec![0u8; WINDOW_BLOCKS as usize * BLOCK];
    file.read_exact_at(&mut d, skip * BLOCK as u64).with_context(|| format!("read the log window of {PARTITION}"))?;
    let out = Path::new(OUT);
    std::fs::create_dir_all(out).with_context(|| format!("make {OUT}"))?;
    std::fs::write(out.join("log.bin"), &d).context("save log.bin")?;
    let (h, page) = report(&d, Some(start + skip))?;
    let mut slots = String::new();
    for index in newest_first(&h).into_iter().rev() {
        let body = slot(&d, &h, index);
        if !body.trim().is_empty() {
            let _ = write!(slots, "===== slot {index} =====\n{body}\n");
        }
    }
    std::fs::write(out.join("slots.txt"), slots).context("save slots.txt")?;
    std::fs::write(out.join("msgbuf.txt"), text(section(&d, h.msg_first as u64, h.msg_blocks as u64))).context("save msgbuf.txt")?;
    let path = out.join("ipados-log.txt");
    std::fs::write(&path, &page).context("save ipados-log.txt")?;
    Ok((path.display().to_string(), page.into_bytes()))
}

#[cfg(test)]
mod tests {
    use super::*;

    fn window_with(slots: &[&str], written: u32, count: u32) -> Vec<u8> {
        let mut d = vec![0u8; WINDOW_BLOCKS as usize * BLOCK];
        d[..8].copy_from_slice(MAGIC);
        d[8..12].copy_from_slice(&1u32.to_le_bytes());
        d[16..24].copy_from_slice(&0x1331d8e5u64.to_le_bytes());
        d[24..32].copy_from_slice(&62450683u64.to_le_bytes());
        for (at, v) in [(36, 1u32), (40, 32), (48, 33), (52, 16), (56, count), (60, written), (64, 243), (68, 122)] {
            d[at..at + 4].copy_from_slice(&v.to_le_bytes());
        }
        d[88..94].copy_from_slice(b"alioth");
        d[BLOCK..BLOCK + 9].copy_from_slice(b"msgbuf ok");
        for (i, s) in slots.iter().enumerate() {
            let at = (33 + i * 16) * BLOCK;
            d[at..at + s.len()].copy_from_slice(s.as_bytes());
        }
        d
    }

    #[test]
    fn newest_slot_first_and_ring_order() {
        let d = window_with(&["zero\n[qud] old", "one\n[qud] new\nMEM totalMiB=5969", "two"], 5, 3);
        let (h, page) = report(&d, Some(62450683)).unwrap();
        assert_eq!(h.boot_id, 0x1331d8e5);
        assert_eq!(h.tag, "alioth");
        // Written 5 times into 3 slots: newest is slot 1, then 0, then 2.
        let order: Vec<usize> = ["slot 1 =", "slot 0 =", "slot 2 ="].iter().map(|s| page.find(s).unwrap()).collect();
        assert!(order[0] < order[1] && order[1] < order[2], "{page}");
        assert!(page.contains("msgbuf ok"));
        assert!(!page.contains("WARNING"));
        // Newest slot is 1: its [qud] row wins over slot 0's.
        assert!(page.contains("[qud] new    (slot 1)"), "{page}");
        assert!(!page.contains("[qud] old    (slot"));
        assert!(page.contains("MEM totalMiB=5969    (slot 1)"));
        assert!(page.find("summary").unwrap() < page.find("===== slot").unwrap());
    }

    #[test]
    fn moved_window_and_empty_window() {
        let d = window_with(&["x"], 1, 3);
        assert!(report(&d, Some(1)).unwrap().1.contains("WARNING"));
        assert!(report(&vec![0u8; WINDOW_BLOCKS as usize * BLOCK], None).is_err());
    }

    #[test]
    fn real_window_if_given() {
        // SKYWARD_IPADOS_LOG=path/to/log.bin checks a window read off the tablet.
        let Ok(path) = std::env::var("SKYWARD_IPADOS_LOG") else { return };
        let d = std::fs::read(path).unwrap();
        let (h, page) = report(&d, None).unwrap();
        assert!(page.len() <= REPORT_MAX + 64);
        assert!(page.contains(&format!("{:016x}", h.boot_id)));
        println!("{}", &page[..page.len().min(1500)]);
    }
}
