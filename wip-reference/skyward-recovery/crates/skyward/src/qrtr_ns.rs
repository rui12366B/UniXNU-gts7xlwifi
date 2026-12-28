//! A QRTR name service for kernels that do not carry one (the SM-T970's
//! 4.19 kernel; Android runs a userspace one). Without it no QMI client in
//! the kernel finds its server: the QCA6390's WLFW service never answers,
//! and the WLAN times out waiting for "FW ready". The protocol follows the
//! control messages the in-kernel name service of later kernels handles.
#![cfg_attr(not(target_os = "android"), allow(dead_code))]

pub const PORT_CTRL: u32 = 0xffff_fffe;
pub const NODE_BCAST: u32 = 0xffff_ffff;

const HELLO: u32 = 2;
const BYE: u32 = 3;
const NEW_SERVER: u32 = 4;
const DEL_SERVER: u32 = 5;
const DEL_CLIENT: u32 = 6;
const NEW_LOOKUP: u32 = 10;
const DEL_LOOKUP: u32 = 11;

pub type Packet = [u8; 20];

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct Server {
    pub service: u32,
    pub instance: u32,
    pub node: u32,
    pub port: u32,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
struct Lookup {
    service: u32,
    instance: u32,
    node: u32,
    port: u32,
}

impl Lookup {
    fn matches(&self, s: &Server) -> bool {
        (self.service == 0 || self.service == s.service) && (self.instance == 0 || self.instance == s.instance)
    }
}

/// One packet to send: to this node and port.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct Out {
    pub node: u32,
    pub port: u32,
    pub packet: Packet,
}

fn word(p: &[u8], i: usize) -> u32 {
    u32::from_le_bytes(p[i * 4..i * 4 + 4].try_into().unwrap())
}

fn packet(cmd: u32, words: [u32; 4]) -> Packet {
    let mut p = [0u8; 20];
    p[..4].copy_from_slice(&cmd.to_le_bytes());
    for (i, w) in words.iter().enumerate() {
        p[4 + i * 4..8 + i * 4].copy_from_slice(&w.to_le_bytes());
    }
    p
}

fn server_packet(cmd: u32, s: &Server) -> Packet {
    packet(cmd, [s.service, s.instance, s.node, s.port])
}

pub fn hello() -> Packet {
    packet(HELLO, [0; 4])
}

pub struct Ns {
    local: u32,
    servers: Vec<Server>,
    lookups: Vec<Lookup>,
    nodes: Vec<u32>,
}

impl Ns {
    pub fn new(local: u32) -> Ns {
        Ns { local, servers: Vec::new(), lookups: Vec::new(), nodes: Vec::new() }
    }

    pub fn servers(&self) -> &[Server] {
        &self.servers
    }

    fn notify(&self, cmd: u32, s: &Server, out: &mut Vec<Out>) {
        for l in self.lookups.iter().filter(|l| l.matches(s)) {
            out.push(Out { node: l.node, port: l.port, packet: server_packet(cmd, s) });
        }
    }

    fn announce_remote(&self, cmd: u32, s: &Server, out: &mut Vec<Out>) {
        for &node in &self.nodes {
            out.push(Out { node, port: PORT_CTRL, packet: server_packet(cmd, s) });
        }
    }

    fn remove_where(&mut self, keep: impl Fn(&Server) -> bool, out: &mut Vec<Out>) {
        let (gone, kept): (Vec<Server>, Vec<Server>) = self.servers.iter().partition(|s| !keep(s));
        self.servers = kept;
        for s in &gone {
            self.notify(DEL_SERVER, s, out);
            if s.node == self.local {
                self.announce_remote(DEL_SERVER, s, out);
            }
        }
    }

    /// Handle one control packet from `node`:`port`; what to send back.
    pub fn handle(&mut self, node: u32, port: u32, p: &[u8]) -> Vec<Out> {
        let mut out = Vec::new();
        if p.len() < 4 {
            return out;
        }
        let mut full = [0u8; 20];
        full[..p.len().min(20)].copy_from_slice(&p[..p.len().min(20)]);
        let p = &full;
        match word(p, 0) {
            HELLO if node != self.local => {
                if !self.nodes.contains(&node) {
                    self.nodes.push(node);
                }
                out.push(Out { node, port, packet: hello() });
                for s in self.servers.iter().filter(|s| s.node == self.local) {
                    out.push(Out { node, port: PORT_CTRL, packet: server_packet(NEW_SERVER, s) });
                }
            }
            BYE => {
                self.nodes.retain(|n| *n != node);
                self.remove_where(|s| s.node != node, &mut out);
            }
            DEL_CLIENT => {
                let (cn, cp) = (word(p, 1), word(p, 2));
                self.lookups.retain(|l| !(l.node == cn && l.port == cp));
                self.remove_where(|s| !(s.node == cn && s.port == cp), &mut out);
            }
            NEW_SERVER => {
                let mut s = Server { service: word(p, 1), instance: word(p, 2), node: word(p, 3), port: word(p, 4) };
                if node == self.local {
                    s.node = node;
                    s.port = port;
                }
                if s.service == 0 {
                    return out;
                }
                self.servers.retain(|o| !(o.node == s.node && o.port == s.port));
                self.servers.push(s);
                if s.node == self.local {
                    self.announce_remote(NEW_SERVER, &s, &mut out);
                }
                self.notify(NEW_SERVER, &s, &mut out);
            }
            DEL_SERVER => {
                let (mut sn, mut sp) = (word(p, 3), word(p, 4));
                if node == self.local {
                    sn = node;
                    sp = port;
                }
                self.remove_where(|s| !(s.node == sn && s.port == sp), &mut out);
            }
            NEW_LOOKUP if node == self.local => {
                let l = Lookup { service: word(p, 1), instance: word(p, 2), node, port };
                for s in self.servers.iter().filter(|s| l.matches(s)) {
                    out.push(Out { node, port, packet: server_packet(NEW_SERVER, s) });
                }
                // An empty server ends the list.
                out.push(Out { node, port, packet: packet(NEW_SERVER, [0; 4]) });
                self.lookups.push(l);
            }
            DEL_LOOKUP => {
                let (svc, ins) = (word(p, 1), word(p, 2));
                self.lookups.retain(|l| !(l.node == node && l.port == port && l.service == svc && l.instance == ins));
            }
            _ => {}
        }
        out
    }
}

/// Start the name service once, on a thread of its own. Binding the control
/// port makes the kernel tell every QMI socket to send its lookups again.
#[cfg(target_os = "android")]
pub fn start() -> anyhow::Result<()> {
    use std::sync::OnceLock;
    static STARTED: OnceLock<Result<(), String>> = OnceLock::new();
    STARTED
        .get_or_init(|| {
            let fd = socket::bind_ctrl().map_err(|e| format!("{e:#}"))?;
            std::thread::Builder::new()
                .name("qrtr-ns".into())
                .spawn(move || socket::run(fd))
                .map_err(|e| format!("start the QRTR name service: {e}"))?;
            Ok(())
        })
        .clone()
        .map_err(anyhow::Error::msg)
}

#[cfg(target_os = "android")]
mod socket {
    use super::*;
    use anyhow::{bail, Result};
    use std::os::fd::{AsRawFd, FromRawFd, OwnedFd};

    const AF_QIPCRTR: i32 = 42;

    #[repr(C)]
    #[derive(Clone, Copy)]
    struct SockaddrQrtr {
        family: u16,
        node: u32,
        port: u32,
    }

    fn addr(node: u32, port: u32) -> SockaddrQrtr {
        SockaddrQrtr { family: AF_QIPCRTR as u16, node, port }
    }

    pub fn bind_ctrl() -> Result<(OwnedFd, u32)> {
        unsafe {
            let fd = libc::socket(AF_QIPCRTR, libc::SOCK_DGRAM | libc::SOCK_CLOEXEC, 0);
            if fd < 0 {
                bail!("open a QRTR socket: {}", std::io::Error::last_os_error());
            }
            let fd = OwnedFd::from_raw_fd(fd);
            let mut sq = addr(0, 0);
            let mut len = std::mem::size_of::<SockaddrQrtr>() as libc::socklen_t;
            if libc::getsockname(fd.as_raw_fd(), &mut sq as *mut _ as *mut libc::sockaddr, &mut len) < 0 {
                bail!("find the local QRTR node: {}", std::io::Error::last_os_error());
            }
            let local = sq.node;
            let bind = addr(local, PORT_CTRL);
            if libc::bind(fd.as_raw_fd(), &bind as *const _ as *const libc::sockaddr, std::mem::size_of::<SockaddrQrtr>() as u32) < 0 {
                bail!("bind the QRTR control port: {}", std::io::Error::last_os_error());
            }
            Ok((fd, local))
        }
    }

    fn send(fd: &OwnedFd, o: &Out) {
        let to = addr(o.node, o.port);
        unsafe {
            libc::sendto(
                fd.as_raw_fd(),
                o.packet.as_ptr() as *const libc::c_void,
                o.packet.len(),
                0,
                &to as *const _ as *const libc::sockaddr,
                std::mem::size_of::<SockaddrQrtr>() as u32,
            );
        }
    }

    pub fn run((fd, local): (OwnedFd, u32)) {
        let _ = skyward_sys::kmsg(&format!("qrtr-ns: serving on node {local}"));
        let mut ns = Ns::new(local);
        send(&fd, &Out { node: NODE_BCAST, port: PORT_CTRL, packet: hello() });
        let mut buf = [0u8; 256];
        loop {
            let mut from = addr(0, 0);
            let mut len = std::mem::size_of::<SockaddrQrtr>() as libc::socklen_t;
            let n = unsafe {
                libc::recvfrom(
                    fd.as_raw_fd(),
                    buf.as_mut_ptr() as *mut libc::c_void,
                    buf.len(),
                    0,
                    &mut from as *mut _ as *mut libc::sockaddr,
                    &mut len,
                )
            };
            if n < 0 {
                let e = std::io::Error::last_os_error();
                if e.kind() == std::io::ErrorKind::Interrupted || e.raw_os_error() == Some(libc::ENETRESET) {
                    continue;
                }
                let _ = skyward_sys::kmsg(&format!("qrtr-ns: stopped: {e}"));
                return;
            }
            if from.node != local && n >= 4 {
                // What the remote processors (the WLAN firmware's node)
                // say and ask for: evidence of what they wait on.
                let p = &buf[..(n as usize).min(20)];
                let w = |i: usize| if p.len() >= i * 4 + 4 { word(p, i) } else { 0 };
                let _ = skyward_sys::kmsg(&format!(
                    "qrtr-ns: node {} port {:#x} cmd {} [{} {} {} {}]",
                    from.node, from.port, w(0), w(1), w(2), w(3), w(4)
                ));
            }
            let before = ns.servers().len();
            for o in ns.handle(from.node, from.port, &buf[..n as usize]) {
                send(&fd, &o);
            }
            if ns.servers().len() > before {
                if let Some(s) = ns.servers().last() {
                    let _ = skyward_sys::kmsg(&format!(
                        "qrtr-ns: server {}:{} at {}:{}",
                        s.service, s.instance, s.node, s.port
                    ));
                }
            }
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    const LOCAL: u32 = 1;
    const FW: u32 = 7;

    #[test]
    fn remote_server_reaches_a_waiting_lookup() {
        let mut ns = Ns::new(LOCAL);
        // The kernel's WLFW client (local port 0x4000) looks up service 69 first.
        let out = ns.handle(LOCAL, 0x4000, &packet(NEW_LOOKUP, [69, 0, 0, 0]));
        assert_eq!(out, vec![Out { node: LOCAL, port: 0x4000, packet: packet(NEW_SERVER, [0; 4]) }]);
        // The firmware says hello, gets one back.
        let out = ns.handle(FW, PORT_CTRL, &hello());
        assert_eq!(out, vec![Out { node: FW, port: PORT_CTRL, packet: hello() }]);
        // Then announces WLFW; the lookup hears of it.
        let out = ns.handle(FW, PORT_CTRL, &packet(NEW_SERVER, [69, 1, FW, 3]));
        assert_eq!(out, vec![Out { node: LOCAL, port: 0x4000, packet: packet(NEW_SERVER, [69, 1, FW, 3]) }]);
        // A later lookup gets it at once.
        let out = ns.handle(LOCAL, 0x4001, &packet(NEW_LOOKUP, [69, 1, 0, 0]));
        assert_eq!(out[0].packet, packet(NEW_SERVER, [69, 1, FW, 3]));
        assert_eq!(out[1].packet, packet(NEW_SERVER, [0; 4]));
        // The firmware goes away: lookups hear DEL_SERVER.
        let out = ns.handle(FW, PORT_CTRL, &packet(BYE, [0; 4]));
        assert!(out.iter().all(|o| o.packet == packet(DEL_SERVER, [69, 1, FW, 3])));
        assert_eq!(out.len(), 2);
        assert!(ns.servers().is_empty());
    }

    #[test]
    fn local_server_is_announced_to_remote_nodes() {
        let mut ns = Ns::new(LOCAL);
        ns.handle(FW, PORT_CTRL, &hello());
        // A local server's own address wins over what the packet claims.
        let out = ns.handle(LOCAL, 0x55, &packet(NEW_SERVER, [15, 2, 0, 0]));
        assert_eq!(out, vec![Out { node: FW, port: PORT_CTRL, packet: packet(NEW_SERVER, [15, 2, LOCAL, 0x55]) }]);
        // A client closing removes its server everywhere.
        let out = ns.handle(LOCAL, PORT_CTRL, &packet(DEL_CLIENT, [LOCAL, 0x55, 0, 0]));
        assert_eq!(out, vec![Out { node: FW, port: PORT_CTRL, packet: packet(DEL_SERVER, [15, 2, LOCAL, 0x55]) }]);
    }

    #[test]
    fn instance_filter_and_short_packets() {
        let mut ns = Ns::new(LOCAL);
        ns.handle(FW, PORT_CTRL, &packet(NEW_SERVER, [69, 1, FW, 3]));
        let out = ns.handle(LOCAL, 9, &packet(NEW_LOOKUP, [69, 2, 0, 0]));
        assert_eq!(out.len(), 1, "instance 2 does not match instance 1");
        assert!(ns.handle(FW, 1, &[1, 2]).is_empty());
    }
}
