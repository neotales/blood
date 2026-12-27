# neotales.ssh

Implements SSH-2 wire encoding, authentication, session channels, SFTP, and TCP client support in Blood.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/ssh --name neotales.ssh
```

## What you can do

**Encode and read SSH wire values.** The reader rejects malformed encodings. 🔒

```blood
let writer = neotales.ssh.WireWriter.new()
writer.write_u8(42u8)
writer.write_string(b"hello")?
let bytes = writer.into_vec()
let reader = neotales.ssh.WireReader.new(bytes)
assert reader.read_u8()? == 42u8
assert reader.read_string()? == b"hello".to_vec()
```

Blood and its crypto are pre-alpha and unaudited. Do not use this package in production or for secrets exposed to timing observers.


**Connect over TCP and run a command.** 🔐 `connect_with_config` is fail closed: populate `known_hosts` unless you deliberately accept unverified host keys. Full recipes: [recipes](docs/recipes.md). Protocol and algorithm matrix: [protocol and algorithms](docs/protocol-and-algorithms.md).

```blood
let cfg = neotales.ssh.SshClientConfig.new("alice", "example.com")
cfg.password = .Some(password)
cfg.known_hosts = .Some(known_hosts)
let client = neotales.ssh.TcpSshClient.connect_with_config(move cfg, "example.com", 22u64)?
let (status, stdout, stderr) = client.exec("echo hello")?
assert status == 0i32
neotales.ssh.TcpSshClient.close(move client)
```

**Verify a host key and resolve ssh_config.** `KnownHosts.verify` returns `Trusted`, `Unknown`, `Mismatch`, `Revoked` or `CertificateAuthority`. `parse_ssh_config(text)` plus `resolve(alias)` reads `Host`, `HostName`, `User`, `Port`, `IdentityFile` and `StrictHostKeyChecking` from text you load yourself. 📁

```blood
let file = neotales.ssh.parse_ssh_config(config_text)?
let entry = file.resolve("db.internal")
let host: str = entry.effective_host("db.internal")
```

**Transfer files with SFTP.** Version 3, over the same authenticated connection as `exec`, `rekey` and `send_keepalive`. SCP one-file encoding and command builders are also exported.

```blood
client.sftp_write_file("/tmp/note.txt", payload)?
let back: Vec<u8> = client.sftp_read_file("/tmp/note.txt")?
assert back == payload
```

Docs: [protocol and algorithms](docs/protocol-and-algorithms.md) covers key exchange (`mlkem768x25519-sha256`, `curve25519-sha256`, `ecdh-sha2-nistp256`), ciphers, MACs, host key algorithms, window flow control and a supported vs not yet supported table. [Recipes](docs/recipes.md) covers password and publickey sign-in, `known_hosts` verification, config resolution, remote commands, SFTP client and server, and SCP.

## Licence

[MIT](../../LICENSE.md)
