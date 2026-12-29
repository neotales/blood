# Protocol and algorithms

This page records what `lib/ssh/src/` implements in Blood 0.0.26. Every row
below was checked against the source files named in the last column or in the
preceding text. Blood and its crypto are pre-alpha and unaudited. Do not use
this package in production or for secrets exposed to timing observers.

## Identity and transport

- Version string: `SSH_VERSION` is `"SSH-2.0-neotales-blood-ssh"` (`kex.blood`).
- Packet transport: `Transport.new()`, `feed`, `recv_packet`, `send_packet`,
  `take_output`, `banner_received`, `peer_banner`, `seq_in`, `seq_out`
  (`transport.blood`). `MAX_PACKET_LEN` and `MAX_PACKET_SEQ` bound accepted
  packets and sequence numbers.
- Wire encoding: `WireWriter` and `WireReader` in `wire.blood`, covering
  `u8`, `u32`, `u64`, bool, byte, string, name-list and mpint values.
  `WireReader.finish()` rejects trailing bytes.
- Rekey: `SshClient.initiate_rekey()`, `SshServer.initiate_rekey()`,
  `TcpSshClient.rekey()` and `MemoryDuplex.rekey()` start a fresh
  `SSH_MSG_KEXINIT` exchange on an authenticated connection. The session
  identifier stays fixed to the first exchange hash; only traffic keys change.
- Keepalive: `build_keepalive_request()` builds a
  `keepalive@openssh.com` global request with want-reply set.
  `SshClient.send_keepalive()`, `TcpSshClient.send_keepalive()` and
  `MemoryDuplex.send_keepalive()` send it and expose the reply through
  `global_request_result` on `SshClient`.
- Compression: both endpoints advertise only `none`. No `zlib` or
  `zlib@openssh.com` compression is implemented (`client.blood` builds the
  `none` list explicitly).
- Strict kex: `kex-strict-s-v00@openssh.com` (server) and
  `kex-strict-c-v00@openssh.com` (client) are pseudo-algorithms, never
  selected as real algorithms. `strict_kex_negotiated(my_kex, peer_kex,
  i_am_client)` reports whether sequence numbers reset on `NEWKEYS`.
- Extension info: `ext-info-c` is advertised by the default client list.
  `build_ext_info(server_sig_algs)` and `parse_ext_info(payload)` handle
  `SSH_MSG_EXT_INFO`; `SshClient.server_sig_algs()` returns the advertised
  `server-sig-algs` list.

## Key exchange

Default client preference order (`default_client_kex_algorithms()`):

| Order | Algorithm | Notes |
| --- | --- | --- |
| 1 | `mlkem768x25519-sha256` | Post-quantum hybrid: ML-KEM-768 plus X25519, SHA-256 exchange hash (`KEX_MLKEM768X25519`). Client sends `ek_mlkem768 \|\| pk_x25519`; server replies `ct_mlkem768 \|\| pk_x25519`. |
| 2 | `curve25519-sha256` | X25519 only. |
| 3 | `ecdh-sha2-nistp256` | NIST P-256 ECDH, SEC1 uncompressed point (65 bytes, `0x04` prefix). |
| 4 | `kex-strict-c-v00@openssh.com` | Pseudo-algorithm, never selected. |
| 5 | `ext-info-c` | Pseudo-algorithm, never selected. |

Default server preference order (`default_server_kex_algorithms()`) is the
same three real algorithms, then `kex-strict-s-v00@openssh.com` only.
`default_kex_algorithms()` returns the client list.

Not in either default list: `diffie-hellman-group14-sha256`,
`diffie-hellman-group-exchange-sha256`, `curve25519-sha256@libssh.org`,
`ecdh-sha2-nistp384`, `ecdh-sha2-nistp521`, and
`sntrup761x25519-sha512@openssh.com`. `negotiate_name(preferred, offered)`
picks the first preferred name the peer also offers, so adding a name to a
custom list in `SshClientConfig.kex_algorithms` does not make an unimplemented
algorithm negotiable: the client and server exchange code only handles the
three names above.

`derive_session_keys(shared, h, session_id, cipher)` derives keys assuming
`hmac-sha2-256`; `derive_session_keys_with_mac(..., mac_name)` takes the MAC
explicitly. `exchange_hash(...)` computes the SHA-256 exchange hash `H`.

## Ciphers and MACs

Default encryption list (`default_encryption_algorithms()`), in order:

| Algorithm | Kind | Notes |
| --- | --- | --- |
| `chacha20-poly1305@openssh.com` | AEAD | OpenSSH variant: two ChaCha20 invocations plus Poly1305. Helpers: `openssh_chacha_seal`, `openssh_chacha_open`, `openssh_chacha_nonce` in `chacha_openssh.blood`. Key derivation uses a 64-byte encryption key and 12-byte IV. |
| `aes256-gcm@openssh.com` | AEAD | AES-256-GCM, 32-byte key, 12-byte IV. |
| `aes256-ctr` | CTR stream | 32-byte key, 16-byte IV, paired with a negotiated MAC. |

Default MAC list (`default_mac_algorithms()`), in order:
`hmac-sha2-256`, `hmac-sha2-512`, `hmac-sha2-256-etm@openssh.com`,
`hmac-sha2-512-etm@openssh.com`. `is_supported_mac_algorithm(name)` and
`mac_is_etm(name)` are public. The AEAD ciphers carry their own tag, so a
negotiated MAC is only applied as a separate packet MAC where the negotiated
combination requires it; encrypt-then-MAC names are accepted for
`aes256-ctr` peers (and the AEAD peers). No other cipher is in the default
list: there is no `aes128-ctr`, `aes192-ctr`, `aes128-gcm@openssh.com`,
3DES, Blowfish, CAST, Arcfour, or `aes*-cbc` support in `src/`.

## Host keys and signatures

Default hostkey list (`default_hostkey_algorithms()`), in order:
`ssh-ed25519`, `ecdsa-sha2-nistp256`, `ecdsa-sha2-nistp384`,
`ecdsa-sha2-nistp521`, `rsa-sha2-256`, `rsa-sha2-512`, `ssh-mldsa-44`,
`ssh-mldsa-65`, `ssh-mldsa-87`.

`default_server_sig_algs()` (advertised in `server-sig-algs`) lists
`ssh-ed25519`, the three ECDSA forms, `rsa-sha2-256` and `rsa-sha2-512`.
It does not list the ML-DSA names.

`HostKeySigner` variants and constructors:

| Signer | Constructor | Algorithm name |
| --- | --- | --- |
| Ed25519 | `HostKeySigner.from_ed25519_seed(seed)`, `generate_ed25519()` | `ssh-ed25519` |
| ECDSA P-256 | `HostKeySigner.from_p256(key)` | `ecdsa-sha2-nistp256` |
| ECDSA P-384 | `HostKeySigner.from_p384(key)` | `ecdsa-sha2-nistp384` |
| ECDSA P-521 | `HostKeySigner.from_p521(key)` | `ecdsa-sha2-nistp521` |
| RSA SHA-256 | `HostKeySigner.from_rsa(key)` | `rsa-sha2-256` |
| RSA SHA-512 | `HostKeySigner.from_rsa_sha512(key)` | `rsa-sha2-512` |
| ML-DSA | `HostKeySigner.from_mldsa(key)` | ML-DSA names above |

Details that matter:

- `ssh-rsa` (SHA-1 signatures) is rejected. An `ssh-rsa` blob is accepted
  only with `rsa-sha2-256` or `rsa-sha2-512` signatures
  (`host_key_algo_matches`, `HostKey.verify`).
- `HostKey.from_blob(data)` validates the blob: Ed25519 key length, ECDSA
  SEC1 point prefix and length and curve name, RSA exponent and modulus
  size bounds. `HostKey.from_openssh_line(line)` parses one OpenSSH public
  key line. `HostKey.to_openssh(key, comment)` renders one.
  `HostKey.fingerprint_sha256(key)` returns the OpenSSH SHA-256 fingerprint.
- `HostKeySigner.sign_as(signer, msg, algo)` signs as a named algorithm
  (for RSA via RFC 8332 names) and fails when the signer cannot produce it.
- `public_key()` on a signer fails with `SshError` for key material that
  cannot be rendered (the code checks each variant before building a blob).

## Authentication

Client side (`SshClientConfig`): `password: Option<str>` and
`signer: Option<HostKeySigner>`. The client tries publickey first when a
signer is set (query packet, then signed packet on
`SSH_MSG_USERAUTH_PK_OK`), otherwise password. `none` auth is used only as
the initial probe that elicits the method list; it never completes sign-in
by itself in this code.

Server side (`ServerAuthPolicy`): `with_user(username)`,
`with_password(username, password)`, `with_authorized_key(key)` build the
policy. `check_password`, `check_publickey` and `check_publickey_alg`
verify requests. The embedded server allows at most 10 auth attempts
(`auth_attempts > 10` fails with `AuthFailed`).

Wire helpers in `auth.blood`: `build_password_request`,
`build_pubkey_query`, `build_pubkey_signed`, `build_pk_ok`,
`build_pk_ok_alg`, `build_auth_failure`, `build_auth_success`,
`parse_auth_request`, `pubkey_signature_data`,
`pubkey_signature_data_alg`, `sig_algo_for_key_blob`. For an `ssh-rsa` blob,
`sig_algo_for_key_blob` returns `rsa-sha2-256`.

## Host key verification and config

- `KnownHosts.parse(text)`, `KnownHosts.new()`, `add_line(line)`,
  `add_host_key(host, port, key, marker)`, `to_text()`, `entries()`,
  `is_empty()`, `len()`. Markers accepted: empty, `@revoked`,
  `@cert-authority`. Plain hosts, `*` and `?` wildcards, negated patterns,
  `[host]:port` tokens and `|1|` hashed host tokens (`hashed_host_token`,
  `host_token`) are matched.
- `KnownHosts.verify(host, port, key)` returns `TrustStatus`: `.Trusted`,
  `.Unknown`, `.Mismatch`, `.Revoked`, `.CertificateAuthority`.
- Client enforcement: `SshClientConfig.known_hosts` plus
  `allow_unverified_host_key: bool` (default `false`, fail closed).
  `TcpSshClient.connect_password` and `connect_pubkey` set
  `allow_unverified_host_key = true` explicitly; their doc comments warn
  about man-in-the-middle exposure. Prefer `connect_with_config` with a
  populated `KnownHosts`.
- `~/.ssh/config`: `parse_ssh_config(text)` returns `SshConfigFile` with
  ordered `entries`. Interpreted keywords only: `Host`, `HostName`, `User`,
  `Port`, `IdentityFile`, `StrictHostKeyChecking` (case-insensitive keys,
  `#` comments, first value wins). Limits: `MAX_SSH_CONFIG_LEN` (1 MiB),
  `MAX_SSH_CONFIG_ENTRIES` (1024). A malformed `Port` or
  `StrictHostKeyChecking` value fails with `InvalidPacket`.
  `SshConfigFile.resolve(file, alias)` merges matching blocks in file order,
  first value wins. `SshConfigEntry.effective_host(entry, alias)` returns
  `HostName` or the alias. `StrictHostKeyChecking` variants: `.Yes`, `.No`,
  `.Ask`, `.AcceptNew`. `.Ask` parses but is documented as unsupported
  interactively here, since there is no interactive prompt in this package.
  There is no code that reads `~/.ssh/config` from disk for you; call
  `parse_ssh_config` with text you read yourself, then
  `resolve(file, alias)` and copy fields into `SshClientConfig`.

## Channels, window flow control, exec and subsystem

Channel builders and parsers live in `channel.blood`:
`build_channel_open`, `build_open_confirmation`, `build_open_failure`,
`build_data`, `build_extended_data`, `build_eof`, `build_close`,
`build_window_adjust`, `build_exec_request`, `build_subsystem_request`,
`build_exit_status_request`, `build_global_request`,
`build_direct_tcpip_open`, plus `parse_channel_open`,
`parse_channel_request`, `parse_direct_tcpip_open`, `parse_global_request`,
`parse_open_confirmation`.

Window flow control (client and embedded server, `client.blood`):

- `CHANNEL_INITIAL_WINDOW = 1048576` (1 MiB) advertised on open and on
  confirmation.
- `CHANNEL_WINDOW_ADJUST_THRESHOLD = 524288` (512 KiB): when remaining
  window drops below this, the receiver sends `MSG_CHANNEL_WINDOW_ADJUST`
  restoring the full initial window.
- Server-to-client exec output is chunked into 32768-byte channel data
  packets, tracking `peer_window_remaining`.
- `MAX_CHANNEL_OUTPUT_LEN = 16777216` (16 MiB) caps collected stdout and
  stderr separately in the client.
- Confirmation packet window is `1048576u32`, max packet `32768u32`.

One channel at a time on `SshClient`: `current_channel_kind` returns
`0` (none), `1` (exec) or `2` (sftp). `open_session()` opens a `session`
channel; `queue_exec(command)` queues an `exec` request;
`queue_sftp()` / `queue_sftp_bytes(framed)` queue an `sftp` subsystem
request. `TcpSshClient` drives sequential channels over one TCP connection:
`exec`, SFTP helpers and `rekey` / `send_keepalive` can be called in any
order, each on a fresh channel id, closing any open channel first.

The embedded `SshServer` accepts `session` opens, answers `exec` with
`ServerConfig.exec_stdout`, `exec_stderr`, `exec_status` (preset values,
same for every exec), answers `subsystem` `sftp` with success and any other
subsystem with failure when want-reply is set, and answers channel requests
it does not otherwise handle with success when want-reply is set. It is a
test and embedding peer, not a general command executor: replace the preset
only by handling channel requests yourself, as `ServerConfig` documents.

`parse_channel_request` also parses `shell`, `env` and `pty-req` payloads
(name/value pair, terminal and window fields and mode string are read and
discarded except for request type). No interactive shell or PTY session
loop is built on top of it in `src/`: there is no `SshClient` method that
requests a PTY or a shell and pumps terminal I/O. See the support matrix.

## SFTP

Protocol version 3 (`SFTP_VERSION = 3u32`). Builders in `sftp.blood` cover
init, open, close, read, write, stat, fstat (builder only, see below),
lstat, opendir, readdir, remove, mkdir, rmdir, realpath and rename, plus
status, handle, data, name and attrs encoders and parsers.

Packet types with builders and constants: `SSH_FXP_INIT`,
`SSH_FXP_OPEN`, `SSH_FXP_CLOSE`, `SSH_FXP_READ`, `SSH_FXP_WRITE`,
`SSH_FXP_LSTAT`, `SSH_FXP_FSTAT`, `SSH_FXP_OPENDIR`, `SSH_FXP_READDIR`,
`SSH_FXP_REMOVE`, `SSH_FXP_MKDIR`, `SSH_FXP_RMDIR`, `SSH_FXP_REALPATH`,
`SSH_FXP_STAT`, `SSH_FXP_RENAME`; replies `SSH_FXP_VERSION`,
`SSH_FXP_STATUS`, `SSH_FXP_HANDLE`, `SSH_FXP_DATA`, `SSH_FXP_NAME`,
`SSH_FXP_ATTRS`. Status codes used: `SSH_FX_OK`, `SSH_FX_EOF`,
`SSH_FX_NO_SUCH_FILE`, `SSH_FX_PERMISSION_DENIED`, `SSH_FX_FAILURE`,
`SSH_FX_BAD_MESSAGE`. Limits: `MAX_SFTP_PACKET_LEN`, `MAX_SFTP_FILE_LEN`,
`MAX_SFTP_FILES`, `MAX_SFTP_HANDLES`, `MAX_SFTP_DIRS`, and on the client
`MAX_SFTP_STREAM_LEN` for the buffered SFTP stream.

In-memory server `SftpServer`:
`SftpServer.new()`, `add_file(path, data)`, `get_file(path)`,
`handle_packet(payload)`. `handle_packet` serves INIT, OPEN, OPENDIR,
CLOSE, READ, WRITE, STAT, LSTAT, REALPATH, READDIR, REMOVE, MKDIR and
RMDIR (see the `if ty ==` chain in `sftp.blood`). Files live in memory;
there is no filesystem-backed server in this package.

TCP client helpers (`TcpSshClient`):
`sftp_read_file`, `sftp_read_file_with_limit`, `sftp_write_file`,
`sftp_stat`, `sftp_mkdir`, `sftp_readdir`, `sftp_remove`, `sftp_rename`,
`sftp_rmdir`. There is no `sftp_fstat` or `sftp_lstat` helper on
`TcpSshClient`; use `sftp_stat`. `MemoryDuplex` exposes
`sftp_read_file` and `sftp_write_file` over the in-memory peer.

Live check: `openssh_live_tests.blood` runs against a real OpenSSH `sshd`
in a container (when Docker is available) and exercises password exec over
ChaCha20-Poly1305, publickey exec over AES-GCM, and SFTP write, read, stat,
mkdir, rename, readdir, remove and rmdir over AES-CTR, plus sequential
exec, keepalive and rekey on one connection.

## SCP

Legacy SCP is encoder and command-builder support only (`scp.blood`):

- `scp_encode_file(mode, name, data)` and
  `scp_encode_file_header(mode, size, name)` build one file transfer.
- `scp_decode_file(bytes)` and `scp_decode_file_header(line)` parse one.
- `scp_upload_command(path)` returns `scp -t -- '<quoted>'` and
  `scp_download_command(path)` returns `scp -f -- '<quoted>'` for a POSIX
  remote shell. Paths that are empty, start with `-`, or contain control
  characters fail with `InvalidPacket`; names with separators, `.` or `..`,
  backslashes or controls are rejected. `MAX_SCP_FILE_LEN` is 64 MiB.
- `ScpTransfer { header, data }` and `ScpFileHeader { mode, size, name }`.

There is no SCP transfer loop on `TcpSshClient`: no method drives the
scp sink and source byte exchange over a channel. Build the command with
`scp_upload_command` or `scp_download_command`, run it with `exec`, and
move bytes with the encoder and decoder above if you need the old protocol.
For file transfer prefer SFTP, which has full client helpers.

## Agent protocol helpers

`agent.blood` implements the SSH agent wire format (message types 11, 12,
13, 14, 5; RSA SHA-2 flags `SSH_AGENT_RSA_SHA2_256 = 2`,
`SSH_AGENT_RSA_SHA2_512 = 4`) with framing limits
`MAX_AGENT_FRAME_LEN` (16 MiB) and `MAX_AGENT_IDENTITIES` (4096):
`agent_frame`, `agent_unframe_frame`, `agent_message_type`,
`encode_agent_request_identities`, `encode_agent_identities_answer`,
`decode_agent_identities_answer`, `encode_agent_sign_request`,
`decode_agent_sign_request`, `decode_agent_sign_request_payload`,
`encode_agent_sign_response`, `decode_agent_sign_response`,
`encode_agent_failure`, plus `AgentIdentity` and `AgentSignRequest`.
`MockAgent` is an in-memory test double (`add_key`, `with_key`,
`identities`, `sign`, `handle`, `wipe`).

There is no socket client for a real `ssh-agent` in this package: nothing
opens `$SSH_AUTH_SOCK`, and `SshClientConfig.signer` takes a
`HostKeySigner`, not an agent. Agent forwarding channel requests
(`auth-agent-req@openssh.com`) do not appear in `src/`.

## Supported vs not yet supported

Verified by searching `lib/ssh/src/` (excluding tests) for the feature
names on the right. "Parsed only" means the payload parser recognises the
request but no client or server loop implements the feature.

| Capability | Status | Evidence |
| --- | --- | --- |
| SSH-2 transport, binary packet protocol | Supported | `transport.blood`, `wire.blood` |
| `mlkem768x25519-sha256` hybrid KEX | Supported | `kex.blood` (`KEX_MLKEM768X25519`), client and server branches in `client.blood` |
| `curve25519-sha256` KEX | Supported | `default_client_kex_algorithms`, `client.blood` |
| `ecdh-sha2-nistp256` KEX | Supported | `p256_ecdh_shared_x`, `client.blood` |
| Diffie-Hellman group KEX, group-exchange KEX | Not supported | No DH group code or names in default lists or `src/` |
| `chacha20-poly1305@openssh.com` | Supported | `chacha_openssh.blood`, default encryption list |
| `aes256-gcm@openssh.com` | Supported | Default encryption list, key derivation in `kex.blood` |
| `aes256-ctr` | Supported | Default encryption list |
| Other ciphers (aes128/192-ctr, aes128-gcm, CBC modes, 3des, blowfish, arcfour) | Not supported | Not in `default_encryption_algorithms()` and no cipher code in `src/` |
| `hmac-sha2-256`, `hmac-sha2-512` | Supported | `default_mac_algorithms()`, `transport.blood` |
| `hmac-sha2-256-etm@openssh.com`, `hmac-sha2-512-etm@openssh.com` | Supported | `default_mac_algorithms()`, `mac_is_etm` |
| Other MACs (hmac-md5, hmac-sha1, umac) | Not supported | `is_supported_mac_algorithm` gates negotiated names |
| Compression (`zlib`, `zlib@openssh.com`) | Not supported | Both endpoints advertise only `none` |
| Strict kex pseudo-algorithms | Supported | `strict_kex_negotiated`, `KEX_STRICT_C`, `KEX_STRICT_S` |
| `ext-info-c` and `server-sig-algs` | Supported | `build_ext_info`, `parse_ext_info`, `SshClient.server_sig_algs()` |
| Ed25519 host keys and signatures | Supported | `HostKeySigner.from_ed25519_seed`, `generate_ed25519` |
| ECDSA P-256, P-384, P-521 host keys | Supported | `from_p256`, `from_p384`, `from_p521`, `HostKey.verify` branches |
| RSA host keys with `rsa-sha2-256` and `rsa-sha2-512` | Supported | `from_rsa`, `from_rsa_sha512`, RFC 8332 matching |
| `ssh-rsa` SHA-1 signatures | Not supported (rejected) | `HostKey.verify` rejects other signature algorithms for RSA keys |
| ML-DSA host key algorithm names in default list | Names listed | `default_hostkey_algorithms()` includes `ssh-mldsa-44/65/87`; `HostKeySigner.from_mldsa` exists. `default_server_sig_algs()` does not advertise them. |
| FIDO/U2F security key algorithms (`sk-ssh-ed25519@openssh.com`, `sk-ecdsa-sha2-nistp256@openssh.com`) | Not supported | No `sk-` names or handling in `src/` |
| Password authentication | Supported | `build_password_request`, `ServerAuthPolicy.check_password`, `TcpSshClient.connect_password` |
| Publickey authentication | Supported | `build_pubkey_query`, `build_pubkey_signed`, `check_publickey_alg`, `TcpSshClient.connect_pubkey` |
| `none` authentication beyond the initial probe | Not a sign-in method here | Client uses it to elicit the method list only |
| Keyboard-interactive authentication | Not supported | No keyboard-interactive code in `src/` |
| GSSAPI authentication | Not supported | No gssapi code in `src/` |
| Hostbased authentication | Not supported | No hostbased code in `src/` |
| `known_hosts` parsing and verification | Supported | `KnownHosts`, `TrustStatus`, hashed and wildcard matching |
| `@revoked` and `@cert-authority` markers | Parsed and reported | `KnownHosts.verify` returns `.Revoked` / `.CertificateAuthority`; no certificate validation is performed |
| SSH certificates (`*-cert-v01@openssh.com`) | Not supported | No certificate parsing in `src/` |
| `~/.ssh/config` file reading from disk | Not supported | `parse_ssh_config(text)` only; caller reads the file |
| `ssh_config` keywords beyond Host, HostName, User, Port, IdentityFile, StrictHostKeyChecking | Not supported (skipped) | `parse_ssh_config` ignores other keywords |
| Interactive `StrictHostKeyChecking ask` prompt | Not supported | `.Ask` parses; documented as unsupported interactively |
| Session channel open, exec, exit-status | Supported | `open_session`, `queue_exec`, `build_exec_request`, `collected_exit_status` |
| Multiple channels on one `SshClient` at once | Not supported | One open channel; `current_channel_kind` is a single value. `TcpSshClient` runs sequential channels on one connection |
| Multiplexing (many simultaneous channels, control sockets) | Not supported | No multiplexer in `src/`; sequential use only |
| Interactive shell (`shell` request loop) | Parsed only | `parse_channel_request` reads `shell`; no client or server shell loop |
| Interactive PTY (`pty-req` session loop, window-change) | Parsed only | `parse_channel_request` reads and discards `pty-req` fields; no PTY API on `SshClient` or `TcpSshClient` |
| `env` channel requests on the wire | Parsed only | `parse_channel_request` reads name and value and discards them |
| Subsystem requests other than `sftp` | Rejected by embedded server | `SshServer` fails non-sftp subsystems when want-reply is set |
| SFTP client over TCP | Supported | `TcpSshClient.sftp_*` helpers |
| SFTP server | Supported (in-memory) | `SftpServer.handle_packet`; files in memory only |
| SFTP version 3 | Supported | `SFTP_VERSION = 3u32` |
| SFTP extensions (hardlink, fsync, copy-data, expand-path, version 4 to 6 packets) | Not supported | No extension packet code in `sftp.blood` |
| SFTP `SSH_FXP_FSTAT` on `TcpSshClient` | Not supported | Builder exists (`build_sftp_stat` covers STAT); no fstat client helper |
| SCP encode and decode one file | Supported | `scp_encode_file`, `scp_decode_file`, mode and size in header |
| SCP transfer driver over a channel | Not supported | Only `scp_upload_command` and `scp_download_command` builders; no transfer loop |
| SCP recursive mode (`-r`, directories) | Not supported | One file per encode and decode; no directory walk |
| `direct-tcpip` channel open payloads | Parsed and recorded | `build_direct_tcpip_open`, `parse_direct_tcpip_open`; embedded server records `last_direct_tcpip` and answers open failure |
| Local port forwarding (`-L`, data plane) | Not supported | No forwarding loop that dials and pumps a `direct-tcpip` channel in `src/` |
| Remote port forwarding (`-R`, `tcpip-forward`, `forwarded-tcpip`) | Not supported | No tcpip-forward code in `src/` |
| Cancel remote forwarding (`cancel-tcpip-forward`) | Not supported | No such code in `src/` |
| X11 forwarding | Not supported | No X11 code in `src/` |
| Agent forwarding (`auth-agent-req@openssh.com`) | Not supported | No such request in `src/` |
| Real `ssh-agent` socket client | Not supported | `MockAgent` in-memory double and wire helpers only |
| Global requests other than keepalive | Negotiated and answered by embedded server with failure | `build_global_request`, `send_global_request`; server answers `keepalive@openssh.com` with success, others with failure |
| Rekey on an authenticated connection | Supported | `initiate_rekey`, `TcpSshClient.rekey` |
| Jump hosts (`ProxyJump`, `-J`) | Not supported | No proxy jump code in `src/` |
| Connection sharing, ControlMaster | Not supported | No such code in `src/` |
