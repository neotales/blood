# Recipes

Concrete Blood 0.0.25 code for the client, server and file transfer paths in
`lib/ssh`. Names below are the real exported names from
`blood map --sig --in lib/ssh`. Blood and its crypto are pre-alpha and
unaudited. Do not use this package in production.

Seed and password values in these snippets stand for values your program
loads from its own secret store. Never hardcode them in a committed file.

## Look up the default algorithm lists

```blood
let kex: Vec<str> = neotales.ssh.default_client_kex_algorithms()
assert kex[0u64] == "mlkem768x25519-sha256"
assert neotales.ssh.default_encryption_algorithms()[0u64] == "chacha20-poly1305@openssh.com"
assert neotales.ssh.default_mac_algorithms().contains("hmac-sha2-512-etm@openssh.com")
```

## Connect over TCP with a prepared config and run a command

`connect_with_config` is fail closed: give it a `SshClientConfig` whose
`known_hosts` is populated unless you deliberately set
`allow_unverified_host_key = true`.

```blood
let signer = neotales.ssh.HostKeySigner.from_ed25519_seed([31u8; 32])
let host_pub: neotales.ssh.HostKey = signer.public_key()?
let kh = neotales.ssh.KnownHosts.new()
kh.add_host_key("example.com", 22u64, host_pub, "")?

let cfg = neotales.ssh.SshClientConfig.new("alice", "example.com")
cfg.password = .Some(password)
cfg.known_hosts = .Some(kh)
let client = neotales.ssh.TcpSshClient.connect_with_config(move cfg, "example.com", 22u64)?
let (status, stdout, stderr) = client.exec("hello")?
assert status == 0i32
assert stdout == std.bytes.of_str("hello\n")
neotales.ssh.TcpSshClient.close(move client)
```

Here `exec` returns `(exit_status: i32, stdout: Vec<u8>, stderr: Vec<u8>)`.
The same authenticated connection can then run more commands, SFTP calls,
`rekey()` and `send_keepalive()` in any order: each operation opens a fresh
channel and closes any channel still open first.

## Connect with password (loopback and tests)

`connect_password(host, port, username, password, encryption)` opts in to
unverified host keys. The last argument is the single cipher to negotiate;
pass an empty string to use the default list. Prefer
`connect_with_config` with `known_hosts` outside loopback tests.

```blood
let client = neotales.ssh.TcpSshClient.connect_password(
    "127.0.0.1", 22u64, "alice", password, "chacha20-poly1305@openssh.com")?
let (status, stdout, _stderr) = client.exec("echo hello-chacha")?
assert status == 0i32
assert stdout == std.bytes.of_str("hello-chacha\n")
neotales.ssh.TcpSshClient.close(move client)
```

## Connect with a public key

```blood
let signer = neotales.ssh.HostKeySigner.from_ed25519_seed(seed32)
let client = neotales.ssh.TcpSshClient.connect_pubkey(
    "127.0.0.1", 22u64, "alice", signer, "aes256-gcm@openssh.com")?
let (status, stdout, _stderr) = client.exec("echo hello-gcm")?
assert status == 0i32
assert stdout == std.bytes.of_str("hello-gcm\n")
neotales.ssh.TcpSshClient.close(move client)
```

For verified host keys with publickey auth, build an `SshClientConfig`, set
`signer = .Some(signer)` and `known_hosts`, then call
`connect_with_config`. The config fields are plain public fields, as in the
first recipe.

## Verify a host key against known_hosts

```blood
let kh = neotales.ssh.KnownHosts.parse(known_hosts_text)?
match kh.verify("example.com", 22u64, server_key) {
    .Trusted => (),
    .Unknown => fail .HostKeyUntrusted,
    .Mismatch => fail .HostKeyUntrusted,
    .Revoked => fail .HostKeyUntrusted,
    .CertificateAuthority => fail .HostKeyUntrusted,
}
```

`KnownHosts.parse(text)` accepts plain hosts, `[host]:port` tokens,
wildcards, negated patterns, `|1|` hashed tokens and the `@revoked` and
`@cert-authority` markers. `verify` reports the marker as
`.Revoked` or `.CertificateAuthority` instead of `.Trusted`, so a marker
entry never silently passes as trusted. `kh.to_text()` renders the store
back to OpenSSH text, and `add_line(line)` appends one parsed line.

## Resolve a host from ssh_config text

There is no disk reader in this package. Read the file yourself, parse the
text, resolve the alias, then copy the fields into `SshClientConfig`.

```blood
let file = neotales.ssh.parse_ssh_config(config_text)?
let entry = file.resolve("db.internal")
let host: str = entry.effective_host("db.internal")
let cfg = neotales.ssh.SshClientConfig.new(
    match entry.user { .Some(u) => u, .None => "alice" },
    host,
)
match entry.port {
    .Some(p) => cfg.port = p,
    .None => (),
}
```

Only `Host`, `HostName`, `User`, `Port`, `IdentityFile` and
`StrictHostKeyChecking` are interpreted, first value wins, with a 1 MiB
input cap and a 1024 block cap. `StrictHostKeyChecking` maps to `.Yes`,
`.No`, `.Ask` or `.AcceptNew`; `.Ask` parses but no interactive prompt is
implemented.

## Run remote commands and keep the connection

```blood
let client = neotales.ssh.TcpSshClient.connect_password(
    "127.0.0.1", 22u64, "alice", password, "")?
let first = client.exec("echo first")?
assert client.send_keepalive()?
client.rekey()?
let second = client.exec("echo after-rekey")?
assert second.1 == std.bytes.of_str("after-rekey\n")
neotales.ssh.TcpSshClient.close(move client)
```

`send_keepalive()` sends `keepalive@openssh.com` and waits for the reply.
`rekey()` runs a fresh key exchange on the live connection; the session id
does not change.

## Transfer files with SFTP over TCP

```blood
let client = neotales.ssh.TcpSshClient.connect_password(
    "127.0.0.1", 22u64, "alice", password, "aes256-ctr")?
let payload: Vec<u8> = std.bytes.of_str("blood sftp payload\n")
client.sftp_write_file("/tmp/blood_sftp.txt", payload.clone())?
let back: Vec<u8> = client.sftp_read_file("/tmp/blood_sftp.txt")?
assert back == payload
assert client.sftp_stat("/tmp/blood_sftp.txt")?.size == payload.len()
client.sftp_mkdir("/tmp/blood_dir")?
client.sftp_rename("/tmp/blood_sftp.txt", "/tmp/blood_renamed.txt")?
let listing: Vec<str> = client.sftp_readdir("/tmp")?
assert listing.contains("blood_renamed.txt")
client.sftp_remove("/tmp/blood_renamed.txt")?
client.sftp_rmdir("/tmp/blood_dir")?
neotales.ssh.TcpSshClient.close(move client)
```

`SftpAttrs.size` is the file size field returned by `sftp_stat`.
`sftp_read_file_with_limit(path, max_len)` fails when the file exceeds the
limit instead of returning a truncated body.

## Drive the in-memory SFTP server directly

`SftpServer` is a protocol peer for tests and embeddings. Files live in
memory; `handle_packet` takes one unframed SFTP payload and returns the
reply payload.

```blood
let server = neotales.ssh.SftpServer.new()
server.add_file("/tmp/note.txt", std.bytes.of_str("note\n"))
let payload = neotales.ssh.sftp_frame(neotales.ssh.build_sftp_init(3u32))
let reply: Vec<u8> = server.handle_packet(payload)?
```

Use `sftp_frame` and `sftp_unframe` when you move packets yourself, and
the `build_sftp_*` helpers (open, read, write, stat, readdir, mkdir,
rename, remove, rmdir, realpath, close) to build requests. The protocol
version is 3 (`SFTP_VERSION`).

## Run an embedded server peer and exec against it

`MemoryDuplex` wires one `SshClient` and one `SshServer` together with no
socket. `ServerConfig.exec_stdout`, `exec_stderr` and `exec_status` are
the preset reply for every exec on that server.

```blood
let host_signer = neotales.ssh.HostKeySigner.from_ed25519_seed([7u8; 32])
let host_pub: neotales.ssh.HostKey = host_signer.public_key()?
let kh = neotales.ssh.KnownHosts.new()
kh.add_host_key("example.com", 22u64, host_pub, "")?

let policy = neotales.ssh.ServerAuthPolicy.new()
policy.with_user("alice")
policy.with_password("alice", password)

let scfg = neotales.ssh.ServerConfig.new(move host_signer)
scfg.auth = policy
scfg.exec_stdout = std.bytes.of_str("hello stdout\n")
scfg.exec_status = 42u32

let ccfg = neotales.ssh.SshClientConfig.new("alice", "example.com")
ccfg.password = .Some(password)
ccfg.known_hosts = .Some(kh)

let duplex = neotales.ssh.MemoryDuplex.new(move ccfg, move scfg)?
duplex.connect()?
let result: neotales.ssh.ExecResult = duplex.exec("hello")?
assert result.stdout == std.bytes.of_str("hello stdout\n")
```

## Use SCP encoding and command builders

SCP here is one-file encode and decode plus the remote command strings.
There is no transfer loop on `TcpSshClient`; run the command with `exec`
and move bytes yourself, or prefer SFTP.

```blood
let bytes: Vec<u8> = neotales.ssh.scp_encode_file(0o644u32, "note.txt", std.bytes.of_str("note\n"))?
let transfer = neotales.ssh.scp_decode_file(bytes)?
assert transfer.header.name == "note.txt"
assert transfer.header.size == 5u64
assert transfer.data == std.bytes.of_str("note\n")
let down: str = neotales.ssh.scp_download_command("/tmp/note.txt")?
let up: str = neotales.ssh.scp_upload_command("/tmp/note.txt")?
```

Both command builders single-quote the path and insert `--` before it.
Paths that are empty, start with `-`, or contain control characters fail
with `SshError.InvalidPacket`.

## Read and write wire values

```blood
let writer = neotales.ssh.WireWriter.new()
writer.write_u8(42u8)
writer.write_string(b"hello")?
let bytes = writer.into_vec()
let reader = neotales.ssh.WireReader.new(bytes)
assert reader.read_u8()? == 42u8
assert reader.read_string()? == b"hello".to_vec()
reader.finish()?
```

## Wipe secrets when done

`SshClient.wipe_secrets()`, `TcpSshClient.close(move client)`,
`SessionKeys.wipe()`, `HostKeySigner.wipe()` and `AuthRequest.wipe()` zero
secret material held in the value. `close` on `TcpSshClient` wipes the
client and closes the socket.
