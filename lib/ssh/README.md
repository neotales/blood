# neotales.ssh

Pure-Blood SSH-2 for `neotales/blood`: RFC 4251 wire codec, binary packet
transport with `curve25519-sha256` and `ecdh-sha2-nistp256` key exchange,
host keys (`ssh-ed25519`, `ecdsa-sha2-nistp256/384/521`, `rsa-sha2-256`,
`ssh-mldsa-44/65/87`), OpenSSH `known_hosts` (including `|1|` HMAC-SHA1
hashed hostnames), password and public-key authentication, session
channels with `neotales.exec`, an SFTP v3 codec plus in-memory server, and an SCP
single-file codec. No FFI; dependencies are the workspace `neotales.crypto` and
`neotales.asn1` packages and Blood `std` (`std.crypto` X25519/Ed25519/SHA-2/HMAC/
ChaCha20-Poly1305/AES-GCM, `std.sys.Random`, `std.sys.Net` for TCP).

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

Packet framing: the u32 body length travels in clear, followed by the
(padded) body. For `chacha20-poly1305@openssh.com` and
`aes256-gcm@openssh.com` the body is AEAD-sealed with a nonce derived
from the packet sequence number (and the negotiated IV for GCM); for
`aes256-ctr` the body is AES-256-CTR encrypted (counter = IV + sequence)
and authenticated with `hmac-sha2-256` over `seq || plaintext`. Note
the clear length differs from OpenSSH's length-encryption variant for
ChaCha20-Poly1305: framing here is self-consistent between this
package's client and server, but is not byte-compatible with OpenSSH
on the Authenticated Encryption framing. Key derivation itself
(RFC 4253 section 7.2) and the exchange hash follow the RFCs.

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
Run them with `blood test lib/ssh`.
