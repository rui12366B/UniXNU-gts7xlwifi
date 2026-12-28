use abootimg_oxide::{binrw::io::Cursor, Header, HeaderV0, HeaderV0Versioned, HeaderV3, OsVersionPatch};
use anyhow::{anyhow, bail, ensure, Context, Result};
use sha1::{Digest, Sha1};
use std::fs;
use std::path::Path;

const PAGE: usize = 4096;
const V2_HEADER_SIZE: usize = 1660;
const SAMSUNG_MARKER: &[u8] = b"SEANDROIDENFORCE";

/// A boot image with header version 2, 3 or 4 (`boot`, `init_boot`, `recovery`).
pub struct BootImage {
    header: ImageHeader,
    pub kernel: Vec<u8>,
    pub ramdisk: Vec<u8>,
}

enum ImageHeader {
    V2(LegacyImage),
    Modern(HeaderV3),
}

struct LegacyImage {
    header: HeaderV0,
    second_bootloader: Vec<u8>,
    recovery_dtbo: Vec<u8>,
    dtb: Vec<u8>,
    samsung_marker: bool,
}

fn section(bytes: &[u8], at: usize, len: u32, what: &str) -> Result<Vec<u8>> {
    at.checked_add(len as usize)
        .and_then(|end| bytes.get(at..end))
        .map(<[u8]>::to_vec)
        .ok_or_else(|| anyhow!("{what} runs past the end of the image"))
}

impl BootImage {
    pub fn read(path: &Path) -> Result<Self> {
        let bytes = fs::read(path).with_context(|| format!("read {}", path.display()))?;
        BootImage::parse(&bytes).with_context(|| format!("read {}", path.display()))
    }

    /// The image `bytes` hold, as a partition holds it: the image, then
    /// whatever fills the partition after it.
    pub fn parse(bytes: &[u8]) -> Result<Self> {
        match Header::parse(&mut Cursor::new(bytes)).context("header")? {
            Header::V3(header) => Self::parse_v3_or_v4(bytes, header),
            Header::V0(header) => Self::parse_v2(bytes, header),
        }
    }

    /// Read an image where the boot chain requires the modern ramdisk layout.
    pub fn parse_modern(bytes: &[u8]) -> Result<Self> {
        match Header::parse(&mut Cursor::new(bytes)).context("header")? {
            Header::V3(header) => Self::parse_v3_or_v4(bytes, header),
            Header::V0(header) => bail!("header version {} predates the ramdisk-only layout", header.header_version()),
        }
    }

    fn parse_v3_or_v4(bytes: &[u8], header: HeaderV3) -> Result<Self> {
        let kernel = section(bytes, HeaderV3::kernel_position(), header.kernel_size, "kernel")?;
        let ramdisk = section(bytes, header.ramdisk_position(), header.ramdisk_size, "ramdisk")?;
        Ok(BootImage { header: ImageHeader::Modern(header), kernel, ramdisk })
    }

    fn parse_v2(bytes: &[u8], header: HeaderV0) -> Result<Self> {
        let HeaderV0Versioned::V2 { recovery_dtbo_size, recovery_dtbo_addr, dtb_size, .. } = header.versioned else {
            bail!("unsupported boot image header version {}", header.header_version());
        };
        let page = header.page_size as usize;
        ensure!(page.is_power_of_two() && page >= V2_HEADER_SIZE, "invalid boot image page size {page}");
        let dtbo_at = header.recovery_dtbo_position();
        ensure!(
            recovery_dtbo_size == 0 || recovery_dtbo_addr == dtbo_at as u64,
            "recovery DTBO offset does not follow the second stage"
        );
        let dtb_at = dtbo_at + aligned(recovery_dtbo_size as usize, page);
        let kernel = section(bytes, header.kernel_position(), header.kernel_size, "kernel")?;
        let ramdisk = section(bytes, header.ramdisk_position(), header.ramdisk_size, "ramdisk")?;
        let second_bootloader = section(bytes, header.second_bootloader_position(), header.second_bootloader_size, "second bootloader")?;
        let recovery_dtbo = section(bytes, dtbo_at, recovery_dtbo_size, "recovery DTBO")?;
        let dtb = section(bytes, dtb_at, dtb_size, "DTB")?;
        let image_end = dtb_at + aligned(dtb.len(), page);
        let samsung_marker = bytes.get(image_end..).is_some_and(|tail| tail.starts_with(SAMSUNG_MARKER));
        let header = ImageHeader::V2(LegacyImage { header, second_bootloader, recovery_dtbo, dtb, samsung_marker });
        Ok(BootImage { header, kernel, ramdisk })
    }

    pub fn header_version(&self) -> u32 {
        match &self.header {
            ImageHeader::V2(legacy) => legacy.header.header_version(),
            ImageHeader::Modern(header) => header.header_version(),
        }
    }

    pub fn osversionpatch(&self) -> &OsVersionPatch {
        match &self.header {
            ImageHeader::V2(legacy) => &legacy.header.osversionpatch,
            ImageHeader::Modern(header) => &header.osversionpatch,
        }
    }

    /// The image with sizes taken from its parts. A version 4 header keeps its
    /// version but carries no boot signature; unlocked bootloaders do not ask
    /// for one.
    pub fn to_bytes(&self) -> Result<Vec<u8>> {
        let mut header = match &self.header {
            ImageHeader::V2(legacy) => return legacy.to_bytes(&self.kernel, &self.ramdisk),
            ImageHeader::Modern(header) => header.clone(),
        };
        header.kernel_size = u32::try_from(self.kernel.len()).context("kernel size")?;
        header.ramdisk_size = u32::try_from(self.ramdisk.len()).context("ramdisk size")?;
        header.v4_signature_size = header.v4_signature_size.map(|_| 0);
        let mut out = Vec::new();
        Header::V3(header).write(&mut out).context("write header")?;
        pad(&mut out, PAGE);
        out.extend_from_slice(&self.kernel);
        pad(&mut out, PAGE);
        out.extend_from_slice(&self.ramdisk);
        pad(&mut out, PAGE);
        Ok(out)
    }
}

impl LegacyImage {
    fn to_bytes(&self, kernel: &[u8], ramdisk: &[u8]) -> Result<Vec<u8>> {
        let mut header = self.header.clone();
        header.kernel_size = u32::try_from(kernel.len()).context("kernel size")?;
        header.ramdisk_size = u32::try_from(ramdisk.len()).context("ramdisk size")?;
        let dtbo_at = header.recovery_dtbo_position();
        let HeaderV0Versioned::V2 { recovery_dtbo_addr, .. } = &mut header.versioned else { unreachable!() };
        if !self.recovery_dtbo.is_empty() {
            *recovery_dtbo_addr = dtbo_at as u64;
        }
        let sections = [kernel, ramdisk, &self.second_bootloader, &self.recovery_dtbo, &self.dtb];
        let mut id = Sha1::new();
        for bytes in sections {
            id.update(bytes);
            id.update((bytes.len() as u32).to_le_bytes());
        }
        header.hash_digest = [0; 32];
        header.hash_digest[..20].copy_from_slice(&id.finalize());

        let page = header.page_size as usize;
        let mut out = Vec::new();
        Header::V0(header).write(&mut out).context("write version 2 header")?;
        pad(&mut out, page);
        for bytes in sections {
            out.extend_from_slice(bytes);
            pad(&mut out, page);
        }
        // Keep Samsung's marker, without the OEM signature for the old image.
        if self.samsung_marker {
            out.extend_from_slice(SAMSUNG_MARKER);
        }
        Ok(out)
    }
}

fn aligned(size: usize, page: usize) -> usize {
    size.div_ceil(page) * page
}

fn pad(out: &mut Vec<u8>, page: usize) {
    out.resize(aligned(out.len(), page), 0);
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn v2_repack_moves_and_preserves_device_trees() {
        let header = HeaderV0 {
            kernel_size: 6,
            kernel_addr: 0x10008000,
            ramdisk_size: 3,
            ramdisk_addr: 0x11000000,
            second_bootloader_size: 6,
            second_bootloader_addr: 0x12000000,
            tags_addr: 0x10000100,
            page_size: PAGE as u32,
            osversionpatch: OsVersionPatch(0),
            board_name: [0; 16],
            hash_digest: [0; 32],
            cmdline: Box::new([0; 1536]),
            versioned: HeaderV0Versioned::V2 {
                recovery_dtbo_size: 7,
                recovery_dtbo_addr: (4 * PAGE) as u64,
                dtb_size: 4,
                dtb_addr: 0x13000000,
            },
        };
        let mut stock = Vec::new();
        Header::V0(header).write(&mut stock).unwrap();
        for bytes in [b"kernel".as_slice(), b"old", b"loader", b"overlay", b"tree"] {
            pad(&mut stock, PAGE);
            stock.extend_from_slice(bytes);
        }
        pad(&mut stock, PAGE);
        stock.extend_from_slice(b"SEANDROIDENFORCESignerVer02");

        assert!(BootImage::parse_modern(&stock).is_err());
        let mut image = BootImage::parse(&stock).unwrap();
        assert_eq!(image.header_version(), 2);
        assert_eq!(image.kernel, b"kernel");
        assert_eq!(image.ramdisk, b"old");
        image.ramdisk = vec![0xa5; PAGE + 1];
        let packed = image.to_bytes().unwrap();
        assert_eq!(&packed[4 * PAGE..4 * PAGE + 6], b"loader");
        assert_eq!(&packed[5 * PAGE..5 * PAGE + 7], b"overlay");
        assert_eq!(&packed[6 * PAGE..6 * PAGE + 4], b"tree");
        assert_eq!(&packed[7 * PAGE..], SAMSUNG_MARKER);
        assert_eq!(u64::from_le_bytes(packed[1636..1644].try_into().unwrap()), (5 * PAGE) as u64);
        assert_eq!(&packed[576..596], b"\x91\xa7\x4d\x24\x5b\x35\x07\x59\xa8\xa6\xd1\x34\x79\x3a\xc4\xde\xba\xa5\xe6\xd9");
        assert_eq!(&packed[596..608], &[0; 12]);
        assert_eq!(BootImage::parse(&packed).unwrap().to_bytes().unwrap(), packed);
    }
}
