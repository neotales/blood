# neotales.ssh

Pure-Blood SSH-2 for `neotales/blood`: RFC 4251 wire codec, binary packet
transport that is wire-compatible with real OpenSSH `sshd` for the
`chacha20-poly1305@openssh.com`, `aes256-gcm@openssh.com`, and
`aes256-ctr` + `hmac-sha2-256` ciphers, `curve25519-sha256` and
`ecdh-sha2-nistp256` key exchange, host keys (`ssh-ed25519`,
`ecdsa-sha2-nistp256/384/521`, `rsa-sha2-256`, `ssh-mldsa-44/65/87`),
OpenSSH `known_hosts` (including `|1|` HMAC-SHA1 hashed hostnames),
password and public-key authentication, the `ssh-userauth` service
request, strict-kex sequence resetting, `SSH_MSG_EXT_INFO`, global
requests (`keepalive@openssh.com`, `hostkeys-00@openssh.com`),
`direct-tcpip` channel opens, a basic `ssh_config` parser, session
channels with `neotales.exec`, a high-level TCP client
(`TcpSshClient`), an SFTP v3 codec plus in-memory server, and an SCP
single-file codec. No FFI; dependencies are the workspace
`neotales.crypto` and `neotales.asn1` packages and Blood `std`
(`std.crypto` X25519/Ed25519/SHA-2/HMAC/AES-GCM, `std.sys.Random`,
`std.sys.Net` for TCP). Tests additionally use
`neotales.test_containers_lite` (`test_deps`) to run live
interoperability tests against a real OpenSSH `sshd` container.

> **Pre-alpha, unaudited.** Blood is pre-alpha with no compatibility
> guarantees before 1.0, and Blood's crypto is unaudited. Do not use this
> package in production or for secrets exposed to timing observers.

## Install

This package lives at `lib/ssh` in the `neotales/blood` workspace:

```blood
Package {
    name: "neotales.ssh"
    deps: [
        Dep { name: "neotales.crypto" }
        Dep { name: "neotales.asn1" }
    ]
    test_deps: [
        Dep { name: "neotales.test_containers_lite" }
    ]
}
```

Call its items with the `neotales.ssh.` prefix, as in the examples below.

## Design

The core is **sans-I/O**: `Transport` queues output bytes and consumes
input bytes without touching a socket. `SshClient` and `SshServer` are
step machines (`poll()`) over a `Transport`. `MemoryDuplex` pumps a
client and server pair against each other in memory, which is how the
test suite drives full handshakes deterministically. The same
transports pump over real TCP: `dial_tcp(host, port)` returns an
`std.os.Fd`; move bytes between the socket (`tcp_send_all` / `tcp_recv`)
and the transport (`take_output` / `feed`) and call `poll()`.

Packet framing follows the OpenSSH wire formats exactly (verified
live against OpenSSH 9.9 `sshd`, see Tests):

- `aes256-gcm@openssh.com` (RFC 5647): the 4-byte plaintext body
  length travels in clear and is passed as additional authenticated
  data; the 12-byte IV is the derived IV with its last eight bytes
  an invocation counter incremented by one per packet; the body is
  padded to a multiple of 16 bytes. Wire: `length || ciphertext ||
  tag`.
- `aes256-ctr` + `hmac-sha2-256` (RFC 4253/4344): the length and
  body are encrypted together with a continuous AES-256-CTR counter
  seeded from the derived IV and advanced by the packet size in
  blocks; the MAC covers `u32_be(seq) || length || body`.
- `chacha20-poly1305@openssh.com` (OpenSSH `PROTOCOL.chacha20poly1305`):
  the derived key is 64 bytes (body key, then length key); the
  length is ChaCha20-encrypted under the length key at counter 0,
  the body (padded to a multiple of 8) under the body key at
  counter 1, and a pure-Blood RFC 8439 Poly1305 tag covers
  `encrypted_length || encrypted_body`, all under the nonce
  `[0,0,0,0] || u64_be(seq)`.

Key derivation itself (RFC 4253 section 7.2) and the exchange hash
follow the RFCs. When both peers advertise the strict-kex
pseudo-algorithms, packet sequence numbers reset to zero on
`NEWKEYS`; clients advertise `ext-info-c` and parse
`SSH_MSG_EXT_INFO` (including `server-sig-algs`); `SSH_MSG_IGNORE`,
`SSH_MSG_DEBUG`, and `SSH_MSG_GLOBAL_REQUEST` (for example
OpenSSH's `hostkeys-00@openssh.com`) are handled gracefully.

`ecdh-sha2-nistp256` performs a real Jacobian-coordinate scalar
multiplication over P-256 (affine peer points are validated against
the curve equation); the shared secret is the affine x-coordinate as
an mpint, per RFC 5656.

## Examples

All snippets assume they run in a `test` block (which infers `fails`)
or a function that propagates failures with `?`.

### 1. Wire codec round-trip

```blood
let mut w = neotales.ssh.WireWriter.new()
w.write_u8(0x2Au8)
w.write_u32(0xDEADBEEFu32)
w.write_string(b"hello")?
w.write_mpint_u64(255u64)?
w.write_name_list(["curve25519-sha256", "ecdh-sha2-nistp256"])?
let bytes = w.into_vec()
let mut r = neotales.ssh.WireReader.new(bytes)
assert r.read_u8()? == 0x2Au8
assert r.read_u32()? == 0xDEADBEEFu32
assert r.read_string()? == b"hello".to_vec()
assert r.read_mpint_u64()? == 255u64
assert r.read_name_list()? == ["curve25519-sha256".clone(), "ecdh-sha2-nistp256".clone()]
```

`mpint_unsigned_bytes` encodes a positive magnitude (zero is empty, a
`0x00` sign byte is prepended when the top bit is set);
`mpint_signed_bytes` normalises a two's-complement value to the
shortest form; `mpint_unsigned_value` reads a positive magnitude back
and rejects negatives.

### 2. Host keys: sign, verify, fingerprint

```blood
let signer = neotales.ssh.HostKeySigner.from_ed25519_seed([7u8; 32])
let public = signer.public_key()?
assert public.algo == "ssh-ed25519"
assert public.fingerprint_sha256().starts_with("SHA256:")
let sig = signer.sign(b"exchange hash")?
assert public.verify(b"exchange hash", sig.clone())
assert !public.verify(b"tampered", sig)
let parsed = neotales.ssh.HostKey.from_openssh_line(public.to_openssh("host"))?
assert parsed.blob() == public.blob()
```

ECDSA signers wrap workspace keys: `from_p256` / `from_p384` /
`from_p521`; RSA is `from_rsa(move key)` and signs with
`rsa-sha2-256`; ML-DSA is `from_mldsa(move key)` for
`ssh-mldsa-44/65/87`. Each signer exposes `algorithm_name()`,
`public_key()`, and `sign(msg) -> signature blob`, and each public key
exposes `verify(msg, signature_blob)`.

### 3. known_hosts with hashed entries

```blood
let mut kh = neotales.ssh.KnownHosts.new()
kh.add_host_key("example.com", 22u64, host_key.clone(), "")
assert kh.verify("example.com", 22u64, host_key.clone()) == neotales.ssh.TrustStatus.Trusted
assert kh.verify("example.com", 22u64, other_key.clone()) == neotales.ssh.TrustStatus.Mismatch
assert kh.verify("missing.example", 22u64, host_key.clone()) == neotales.ssh.TrustStatus.Unknown

let salt: Vec<u8> = []   // exactly 20 bytes
let hashed = neotales.ssh.hashed_host_token("secret.example", salt)?
let line = "${hashed} ${host_key.to_openssh("")}"
let parsed = neotales.ssh.KnownHosts.parse(line)?
assert parsed.verify("secret.example", 22u64, host_key.clone()) == neotales.ssh.TrustStatus.Trusted
```

Parsing handles plain hosts, `[host]:port`, comma lists, `*`/`?`
wildcards (case-insensitive), `!` negation, `@revoked`,
`@cert-authority`, and `|1|salt|hash` HMAC-SHA1 entries. `verify`
returns `Revoked` ahead of any exact match, then `Trusted`, then
`CertificateAuthority`, then `Mismatch` when an entry matches the host
with a different blob, else `Unknown`.

### 4. Full in-memory handshake, auth, and exec

`MemoryDuplex` pumps client and server transports against each other.
The server's `exec_stdout` / `exec_stderr` / `exec_status` fields are
the embedded handler result returned for an `neotales.exec` request; an
embedder handling channel requests itself would replace that preset.

```blood
provide { std.sys.Random.Fixed } {
    let host_signer = neotales.ssh.HostKeySigner.from_ed25519_seed([7u8; 32])
    let host_pub = host_signer.public_key()?
    let mut kh = neotales.ssh.KnownHosts.new()
    kh.add_host_key("example.com", 22u64, host_pub, "")

    let mut scfg = neotales.ssh.ServerConfig.new(move host_signer)
    let mut policy = neotales.ssh.ServerAuthPolicy.new()
    policy.with_password("alice", "wonderland")
    scfg.auth = policy
    scfg.exec_stdout = b"hello stdout\n".to_vec()
    scfg.exec_status = 42u32

    let mut ccfg = neotales.ssh.SshClientConfig.new("alice", "example.com")
    ccfg.password = .Some("wonderland".clone())
    ccfg.known_hosts = .Some(kh)

    let mut d = neotales.ssh.MemoryDuplex.new(move ccfg, move scfg)?
    let result = d.exec("echo hello")?
    assert result.stdout == b"hello stdout\n".to_vec()
    assert result.exit_status == 42u32
}
```

The negotiation covers `curve25519-sha256` then
`ecdh-sha2-nistp256`; ciphers `chacha20-poly1305@openssh.com`,
`aes256-gcm@openssh.com`, `aes256-ctr` (with `hmac-sha2-256`); and
password plus public-key authentication. Clients verify the exchange
signature and, when `known_hosts` is configured, require a `Trusted`
verdict before sending `SSH_MSG_NEWKEYS`.

### 5. SFTP v3 over the same duplex

```blood
provide { std.sys.Random.Fixed } {
    // ... build `d` as in example 4 ...
    d.sftp_write_file("/tmp/note.txt", b"sftp payload bytes")?
    let back = d.sftp_read_file("/tmp/note.txt")?
    assert back == b"sftp payload bytes".to_vec()
}
```

The codec (`build_sftp_open`, `build_sftp_read`, `build_sftp_write`,
`build_sftp_close`, `build_sftp_stat`, `build_sftp_realpath`,
`build_sftp_opendir` / `build_sftp_readdir`, `build_sftp_remove`,
status/handle/data/name/attrs builders and parsers, `SftpOpenFlags`,
`SftpAttrs`) frames packets as `u32 length || payload` inside channel
data. `SftpServer` is an in-memory filesystem (`add_file`, `get_file`,
`handle_packet`) used by `SshServer` when the client requests the
`sftp` subsystem.

### 6. SCP single-file codec

```blood
let header = neotales.ssh.scp_encode_file_header(0o644u32, 5u64, "a.txt")?
let transfer = neotales.ssh.scp_encode_file(0o644u32, "a.txt", b"hello")?
let decoded = neotales.ssh.scp_decode_file(transfer)?
assert decoded.data == b"hello".to_vec()
assert neotales.ssh.scp_upload_command("/tmp/a.txt")? == "scp -t /tmp/a.txt"
assert neotales.ssh.scp_download_command("/tmp/a.txt")? == "scp -f /tmp/a.txt"
```

### 7. Real TCP sessions and `ssh_config`

`TcpSshClient` wraps `dial_tcp` plus the `SshClient` poll loop:

```blood
let mut tc = neotales.ssh.TcpSshClient.connect_password(
    "127.0.0.1", 22u64, "root", "testpass", "aes256-ctr")?
defer neotales.ssh.TcpSshClient.close(move tc)
let r = tc.exec("echo hello")?
assert r.0 == 0i32
assert r.1 == b"hello\\n".to_vec()
tc.sftp_write_file("/tmp/note.txt", b"payload")?
let back = tc.sftp_read_file("/tmp/note.txt")?
```

`connect_pubkey` takes a `HostKeySigner` instead of a password;
`connect_with_config` drives a prepared `SshClientConfig` (for
example with `known_hosts`). One `TcpSshClient` drives one session
channel: one `exec`, or an SFTP write/read sequence, per connection.

`parse_ssh_config(text)?` parses `Host` blocks with `HostName`,
`User`, `Port`, `IdentityFile`, and `StrictHostKeyChecking`;
`SshConfigFile.resolve(file, alias)` returns the effective entry
(first matching value wins, as in OpenSSH).

## Errors

`SshError` covers packet and protocol failures without carrying
attacker-controlled bytes: `InvalidPacket`, `UnexpectedEof`,
`ProtocolError`, `KexFailed`, `AuthFailed`, `HostKeyUntrusted`,
`ChannelError`, `SftpError`, `IoError`, `CryptoError`, and
`OutputLimitExceeded` (strings, packets, and SFTP bodies are capped).

## Tests

`src/ssh_tests.blood` covers wire/mpint edges, host-key sign/verify
for Ed25519, P-256/P-384/P-521, RSA-2048, and ML-DSA-44 plus SHA-256
fingerprints, `known_hosts` parsing and decisions (plain, ports,
wildcards, revoked, hashed, mismatch/unknown), encrypted-packet
tamper rejection, full client/server handshakes for all three
ciphers, ECDH-P256 exchange, password and public-key auth (including
wrong-password and untrusted-host rejection), `neotales.exec` with
stdout/stderr/exit-status, SFTP write/read, and SCP round-trips.
`src/parity_tests.blood` covers the OpenSSH parity surface:
ChaCha20 keystream/Poly1305 vectors, strict-kex and ext-info
negotiation, global requests, `direct-tcpip` opens, the service
request, and `ssh_config` parsing.

`src/openssh_live_tests.blood` proves wire compatibility against a
real OpenSSH `sshd`: gated on
`neotales.test_containers_lite.is_available()` (skips cleanly where
Docker is absent), it starts an `alpine:3.21` container that
installs OpenSSH, sets a root password and an authorized Ed25519
key, and then runs all three ciphers live — ChaCha20-Poly1305 with
password `exec`, AES-GCM with public-key `exec`, and AES-CTR with
an SFTP write/read round-trip. The container is always removed
(`defer c.stop()`). Run everything with `blood test lib/ssh`.
