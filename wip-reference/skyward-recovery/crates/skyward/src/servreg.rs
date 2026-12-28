//! The service registry locator (QMI service 64), which Android's pd-mapper
//! serves: given a service name such as "wlan/fw" it answers which protection
//! domains run it. Remote processors look it up before they start their
//! services; on the SM-T970 the QCA6390 firmware stops before asking for
//! memory when the host has none. Domains come from the device's own
//! *.jsn files (vendor firmware), read at run time.
#![cfg_attr(not(target_os = "android"), allow(dead_code))]

use std::path::Path;

pub const SERVICE: u32 = 64;
pub const VERSION: u32 = 1;
pub const INSTANCE: u32 = 1;
const GET_DOMAIN_LIST: u16 = 0x21;
const QMI_RESPONSE: u8 = 2;
/// How many domains one answer carries; the client asks again from an offset.
const PER_ANSWER: usize = 32;

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Domain {
    /// "soc/domain/subdomain", such as "msm/modem/wlan_pd".
    pub name: String,
    pub instance: u32,
    /// "provider/service", such as "wlan/fw".
    pub service: String,
    pub data_valid: bool,
    pub data: u32,
}

/// Domains from one pd-mapper JSON file.
pub fn parse_jsn(text: &str) -> Vec<Domain> {
    let Ok(v) = serde_json::from_str::<serde_json::Value>(text) else { return Vec::new() };
    let d = &v["sr_domain"];
    let part = |k: &str| d[k].as_str().unwrap_or("");
    let name = format!("{}/{}/{}", part("soc"), part("domain"), part("subdomain"));
    let instance = d["qmi_instance_id"].as_u64().unwrap_or(0) as u32;
    let services = match &v["sr_service"] {
        serde_json::Value::Array(a) => a.clone(),
        other => vec![other.clone()],
    };
    services
        .iter()
        .filter_map(|s| {
            let provider = s["provider"].as_str()?;
            let service = s["service"].as_str()?;
            Some(Domain {
                name: name.clone(),
                instance,
                service: format!("{provider}/{service}"),
                data_valid: s["service_data_valid"].as_u64().unwrap_or(0) != 0,
                data: s["service_data"].as_u64().unwrap_or(0) as u32,
            })
        })
        .collect()
}

/// Every domain in the *.jsn files of these folders.
pub fn load(dirs: &[&Path]) -> Vec<Domain> {
    let mut all = Vec::new();
    for dir in dirs {
        let Ok(entries) = std::fs::read_dir(dir) else { continue };
        for e in entries.flatten() {
            let p = e.path();
            if p.extension().is_some_and(|x| x == "jsn") {
                if let Ok(t) = std::fs::read_to_string(&p) {
                    all.extend(parse_jsn(&t));
                }
            }
        }
    }
    all
}

fn tlv(out: &mut Vec<u8>, kind: u8, value: &[u8]) {
    out.push(kind);
    out.extend_from_slice(&(value.len() as u16).to_le_bytes());
    out.extend_from_slice(value);
}

/// The request's TLVs: service name (0x01) and optional offset (0x10).
fn parse_request(body: &[u8]) -> (String, u32) {
    let (mut name, mut offset) = (String::new(), 0);
    let mut i = 0;
    while i + 3 <= body.len() {
        let kind = body[i];
        let len = u16::from_le_bytes([body[i + 1], body[i + 2]]) as usize;
        let Some(v) = body.get(i + 3..i + 3 + len) else { break };
        match kind {
            0x01 => name = String::from_utf8_lossy(v).trim_end_matches('\0').to_string(),
            0x10 if len >= 4 => offset = u32::from_le_bytes(v[..4].try_into().unwrap()),
            _ => {}
        }
        i += 3 + len;
    }
    (name, offset)
}

/// Answer one QMI message; none for anything but a domain list request.
pub fn answer(domains: &[Domain], msg: &[u8]) -> Option<(String, Vec<u8>)> {
    if msg.len() < 7 || msg[0] != 0 {
        return None;
    }
    let txn = u16::from_le_bytes([msg[1], msg[2]]);
    let id = u16::from_le_bytes([msg[3], msg[4]]);
    if id != GET_DOMAIN_LIST {
        return None;
    }
    let len = u16::from_le_bytes([msg[5], msg[6]]) as usize;
    let (name, offset) = parse_request(&msg[7..(7 + len).min(msg.len())]);
    let matching: Vec<&Domain> = domains.iter().filter(|d| d.service == name).collect();
    let mut body = Vec::new();
    if matching.is_empty() {
        // QMI_RESULT_FAILURE, QMI_ERR_INVALID_ID: no such service.
        tlv(&mut body, 0x02, &[1, 0, 0x29, 0]);
    } else {
        tlv(&mut body, 0x02, &[0, 0, 0, 0]);
        tlv(&mut body, 0x10, &(matching.len() as u16).to_le_bytes());
        tlv(&mut body, 0x11, &1u16.to_le_bytes());
        let page: Vec<&&Domain> = matching.iter().skip(offset as usize).take(PER_ANSWER).collect();
        let mut list = vec![page.len() as u8];
        for d in page {
            let n = d.name.as_bytes();
            list.push(n.len().min(64) as u8);
            list.extend_from_slice(&n[..n.len().min(64)]);
            list.extend_from_slice(&d.instance.to_le_bytes());
            list.push(d.data_valid as u8);
            list.extend_from_slice(&d.data.to_le_bytes());
        }
        tlv(&mut body, 0x12, &list);
    }
    let mut out = vec![QMI_RESPONSE];
    out.extend_from_slice(&txn.to_le_bytes());
    out.extend_from_slice(&id.to_le_bytes());
    out.extend_from_slice(&(body.len() as u16).to_le_bytes());
    out.extend_from_slice(&body);
    Some((name, out))
}

/// Serve the locator on a QRTR port of its own, once.
#[cfg(target_os = "android")]
pub fn start(dirs: &[&Path]) -> anyhow::Result<()> {
    use std::sync::OnceLock;
    static STARTED: OnceLock<Result<(), String>> = OnceLock::new();
    let domains = load(dirs);
    STARTED
        .get_or_init(move || {
            let _ = skyward_sys::kmsg(&format!("servreg: {} domain entries", domains.len()));
            let fd = sock::open().map_err(|e| format!("{e:#}"))?;
            std::thread::Builder::new()
                .name("servreg".into())
                .spawn(move || sock::run(fd, domains))
                .map_err(|e| format!("start the service locator: {e}"))?;
            Ok(())
        })
        .clone()
        .map_err(anyhow::Error::msg)
}

#[cfg(target_os = "android")]
mod sock {
    use super::*;
    use anyhow::{bail, Result};
    use std::os::fd::{AsRawFd, FromRawFd, OwnedFd};

    #[repr(C)]
    struct Sq {
        family: u16,
        node: u32,
        port: u32,
    }

    pub fn open() -> Result<OwnedFd> {
        unsafe {
            let fd = libc::socket(42, libc::SOCK_DGRAM | libc::SOCK_CLOEXEC, 0);
            if fd < 0 {
                bail!("open a QRTR socket: {}", std::io::Error::last_os_error());
            }
            let fd = OwnedFd::from_raw_fd(fd);
            let mut me = Sq { family: 42, node: 0, port: 0 };
            let mut len = std::mem::size_of::<Sq>() as libc::socklen_t;
            if libc::getsockname(fd.as_raw_fd(), &mut me as *mut _ as *mut libc::sockaddr, &mut len) < 0 {
                bail!("QRTR address: {}", std::io::Error::last_os_error());
            }
            // Register with the name service: NEW_SERVER to the control port.
            let mut pkt = [0u8; 20];
            for (i, w) in [4u32, SERVICE, VERSION | (INSTANCE << 8), me.node, me.port].iter().enumerate() {
                pkt[i * 4..i * 4 + 4].copy_from_slice(&w.to_le_bytes());
            }
            let ctrl = Sq { family: 42, node: me.node, port: crate::qrtr_ns::PORT_CTRL };
            if libc::sendto(fd.as_raw_fd(), pkt.as_ptr() as *const _, 20, 0, &ctrl as *const _ as *const libc::sockaddr, 12) < 0 {
                bail!("register the service locator: {}", std::io::Error::last_os_error());
            }
            Ok(fd)
        }
    }

    pub fn run(fd: OwnedFd, domains: Vec<Domain>) {
        let mut buf = [0u8; 1024];
        loop {
            let mut from = Sq { family: 0, node: 0, port: 0 };
            let mut len = std::mem::size_of::<Sq>() as libc::socklen_t;
            let n = unsafe {
                libc::recvfrom(fd.as_raw_fd(), buf.as_mut_ptr() as *mut _, buf.len(), 0, &mut from as *mut _ as *mut libc::sockaddr, &mut len)
            };
            if n < 0 {
                let e = std::io::Error::last_os_error();
                if e.kind() == std::io::ErrorKind::Interrupted || e.raw_os_error() == Some(libc::ENETRESET) {
                    continue;
                }
                let _ = skyward_sys::kmsg(&format!("servreg: stopped: {e}"));
                return;
            }
            if from.port == crate::qrtr_ns::PORT_CTRL {
                continue;
            }
            if let Some((name, reply)) = answer(&domains, &buf[..n as usize]) {
                let _ = skyward_sys::kmsg(&format!("servreg: node {} asks for {name:?}", from.node));
                unsafe {
                    libc::sendto(fd.as_raw_fd(), reply.as_ptr() as *const _, reply.len(), 0, &from as *const _ as *const libc::sockaddr, len);
                }
            } else {
                let _ = skyward_sys::kmsg(&format!("servreg: node {} sent {} bytes it does not answer", from.node, n));
            }
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    const JSN: &str = r#"{"sr_domain":{"soc":"msm","domain":"modem","subdomain":"wlan_pd","qmi_instance_id":180},
        "sr_service":[{"provider":"wlan","service":"fw","service_data_valid":0,"service_data":0}]}"#;

    fn request(txn: u16, name: &str) -> Vec<u8> {
        let mut body = Vec::new();
        tlv(&mut body, 0x01, name.as_bytes());
        let mut m = vec![0];
        m.extend_from_slice(&txn.to_le_bytes());
        m.extend_from_slice(&GET_DOMAIN_LIST.to_le_bytes());
        m.extend_from_slice(&(body.len() as u16).to_le_bytes());
        m.extend_from_slice(&body);
        m
    }

    #[test]
    fn answers_a_known_service() {
        let d = parse_jsn(JSN);
        assert_eq!(d, vec![Domain { name: "msm/modem/wlan_pd".into(), instance: 180, service: "wlan/fw".into(), data_valid: false, data: 0 }]);
        let (name, r) = answer(&d, &request(7, "wlan/fw")).unwrap();
        assert_eq!(name, "wlan/fw");
        assert_eq!(&r[..5], &[2, 7, 0, 0x21, 0]);
        // result ok, total 1, rev 1, then the list with "msm/modem/wlan_pd".
        let body = &r[7..];
        assert_eq!(&body[..7], &[0x02, 4, 0, 0, 0, 0, 0]);
        assert_eq!(&body[7..12], &[0x10, 2, 0, 1, 0]);
        let list = &body[17..];
        assert_eq!(list[0], 0x12);
        assert_eq!(list[3], 1, "one domain");
        assert_eq!(list[4] as usize, "msm/modem/wlan_pd".len());
        assert_eq!(&list[5..22], b"msm/modem/wlan_pd");
        assert_eq!(&list[22..26], &180u32.to_le_bytes());
    }

    #[test]
    fn unknown_service_fails_and_other_messages_are_ignored() {
        let (_, r) = answer(&[], &request(1, "x/y")).unwrap();
        assert_eq!(&r[7..14], &[0x02, 4, 0, 1, 0, 0x29, 0]);
        let mut other = request(1, "x/y");
        other[3] = 0x22;
        assert!(answer(&[], &other).is_none());
    }
}
