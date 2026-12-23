# neotales.ospm.core (Blood)

Validated package identifiers, safe install/remove options, and the
security primitives every ospm backend shares — with zero dependencies.
A Blood port of
[`rs-ospm`'s core crate](https://github.com/neotales/rs-ospm/tree/dev/core)
(`PackageName` validation, stderr sanitization, IANA non-global IP and
localhost checks), extended with scoped names (`@scope/pkg`,
`owner/repo`) and loose IPv4-literal recognition. Pure in-memory: no
I/O, no process execution, no DNS resolution.

## Install

This package lives at `lib/ospm/core` in the `neotales/blood`
workspace:

```sh
blood pkg add github:neotales/blood@v0.1.0 --path lib/ospm/core
```

Examples below are from a consuming package, so names carry the
`neotales.ospm.core.` prefix.

## Examples

**Validated identifiers.** `PackageName.new` rejects empty and
over-256-byte names, a leading `-` (so a name can never be re-read as
a CLI flag downstream), whitespace/NUL/control bytes, shell
metacharacters, and malformed shapes. `VersionSpec.new` rejects empty
specs, a leading `-`, and whitespace/control/bidi characters, but
keeps manager syntax (`>=1.2,<2`, `^3.0`, `1.0+build`) verbatim.

```blood
pub fn curl_ref() -> neotales.ospm.core.PackageRef fails { neotales.ospm.core.OspmError } {
    neotales.ospm.core.PackageRef.from_strs("curl", .Some("8.5.0"))?
}
// curl_ref()?.name.as_str() == "curl"
// curl_ref()?.version  is .Some(VersionSpec "8.5.0")

let scoped = neotales.ospm.core.PackageName.new("@scope/pkg")?
// scoped.as_str() == "@scope/pkg"

assert neotales.ospm.core.PackageName.is_valid("github.com/owner/repo")
assert !neotales.ospm.core.PackageName.is_valid("-force")
assert !neotales.ospm.core.PackageName.is_valid("foo;rm -rf /")
assert !neotales.ospm.core.PackageName.is_valid("foo bar")
assert neotales.ospm.core.VersionSpec.is_valid(">=1.2,<2")
assert !neotales.ospm.core.VersionSpec.is_valid("--force")
```

**Safe option defaults.** Elevation is opt-in, interaction is off by
default, and `timeout_ms: 0` defers to the backend's own timeout.
Omitted fields in a struct literal take these defaults.

```blood
let opts = neotales.ospm.core.InstallOptions.new()
// opts.allow_elevated == false, opts.non_interactive == true
// opts.force == false, opts.global == false, opts.timeout_ms == 0u64

let tuned = neotales.ospm.core.InstallOptions { timeout_ms: 5000u64, global: true }
// tuned.non_interactive == true (the default), tuned.timeout_ms == 5000u64

let removal = neotales.ospm.core.RemoveOptions { purge: true }
// removal.allow_elevated == false, removal.purge == true

assert neotales.ospm.core.ManagerKind.FreeBsdPkg.as_str() == "freebsd-pkg"
assert neotales.ospm.core.ManagerKind.all().len() == 33u64
```

**Sanitized, redacted stderr.** ANSI sequences, C0/C1 controls, and
bidi overrides are stripped (tab and newline survive); URL userinfo
credentials in any scheme are redacted; output is truncated on a
UTF-8 boundary with a marker.

```blood
let clean = neotales.ospm.core.sanitize_stderr(
    "fetch https://user:secret@dl.example.org/a \u{1b}[31mfailed\u{1b}[0m", 1000u64)
// clean == "fetch https://[REDACTED]@dl.example.org/a failed"

let capped = neotales.ospm.core.sanitize_stderr("aaaaaaaaaa", 20u64)
// capped == "aaaaaaaaaa" (fits, no marker)

let truncated = neotales.ospm.core.sanitize_stderr(std.text.repeat("a", 100u64), 20u64)
// truncated == "aaaaa\n...[truncated]" (20 bytes: 5 kept + 15-byte marker)
```

**Errors never leak.** `OspmError.command_failed` sanitizes the
captured detail at construction, and `message()` sanitizes again, so
even a directly built `CommandFailed` cannot leak credentials or
terminal escapes into a log line.

```blood
let err = neotales.ospm.core.OspmError.command_failed(
    "apt", 100i32, "fetch https://user:secret@dl.example.org/a failed")
// err.message() == "command failed: apt (exit 100): fetch https://[REDACTED]@dl.example.org/a failed"
```

**SSRF guards.** `is_non_global_ipv4`/`is_non_global_ipv6` implement
the IANA special-purpose ranges (the brief's list plus TEST-NETs,
benchmarking, documentation, NAT64, Teredo, and 6to4 from the Rust
reference). `is_blocked_hostname` adds localhost/`*.local`/`*.internal`
names and IP literals — including loose `inet_aton` forms such as
`127.1`, `2130706433`, and `0x7f000001`. `validate_https_url` requires
`https://`, rejects URL credentials (→ `InvalidUrl`), and rejects
blocked hosts (→ `BlockedHost`).

```blood
assert neotales.ospm.core.is_non_global_ipv4([127u8, 0u8, 0u8, 1u8])
assert !neotales.ospm.core.is_non_global_ipv4([8u8, 8u8, 8u8, 8u8])
assert neotales.ospm.core.is_blocked_hostname("169.254.169.254")
assert neotales.ospm.core.is_blocked_hostname("sub.localhost.")
assert !neotales.ospm.core.is_blocked_hostname("8.8.8.8")

pub fn fetch_url_ok(url: str) -> bool {
    match (try neotales.ospm.core.validate_https_url(url)) {
        .Ok(checked) => checked.starts_with("https://"),
        .Err(.InvalidUrl) => false,
        .Err(.BlockedHost) => false,
        .Err(other) => other.message() == "",
    }
}
// fetch_url_ok("https://example.com/file") == true
// fetch_url_ok("http://example.com/file") == false
// fetch_url_ok("https://user@example.com/file") == false
// fetch_url_ok("https://127.0.0.1/file") == false
// fetch_url_ok("https://[::ffff:127.0.0.1]/file") == false
```

## API overview

### Errors (`error.blood`)

- `OspmError`: `InvalidPackageName`, `InvalidVersion`, `InvalidUrl`,
  `BlockedHost`, `NotAvailable`, `NotFound`, `PermissionDenied`,
  `CommandFailed { program: str, code: i32, detail: str }`,
  `ChecksumMismatch`, `IoError`, `ParseError`.
- `OspmError.message(err)` / `describe(err)`: one-line redacted
  description; the `CommandFailed` detail is sanitized at render time.
- `OspmError.command_failed(program, code, detail)`: constructor that
  sanitizes `detail` on the way in.
- `MAX_ERROR_STDERR_BYTES` = 65536.

### Validated types (`types.blood`)

- `PackageName` (private inner string): `new`/`is_valid` (fails
  `InvalidPackageName`), `as_str`, `value`, `into_string`.
  Rules: 1–256 bytes; leading `-` rejected; `.`/`..` rejected; bytes
  limited to ASCII alphanumerics and `. + - _ : @ /`; at most one `:`,
  never leading/trailing; `/`-segments non-empty and not `.`/`..`;
  `@` only as a `@scope/pkg` prefix.
- `VersionSpec` (private inner string): `new`/`is_valid` (fails
  `InvalidVersion`), `as_str`, `value`, `into_string`.
  Rules: non-empty; no leading `-`; no whitespace (including Unicode
  spaces/NEL/NBSP), NUL, C0/C1 controls, or bidi controls.
- `MAX_PACKAGE_NAME_LEN` = 256.
- `PackageRef { name, version }`: `new`, `with_version`,
  `with_version_str` (fails `InvalidVersion`), `from_strs` (fails
  `InvalidPackageName`/`InvalidVersion` as applicable).
- `InstalledPackage { name, version, source }` and
  `SearchEntry { name, version, description }`, with `new`
  constructors.
- `InstallOptions` (`new`, field defaults): `allow_elevated = false`,
  `non_interactive = true`, `force = false`, `global = false`,
  `timeout_ms = 0` (backend default).
- `RemoveOptions` (`new`, field defaults): `allow_elevated = false`,
  `non_interactive = true`, `purge = false`, `timeout_ms = 0`.
- `ManagerKind`: all 33 kinds (`Apt` … `Archive`) with `as_str`/
  `message` (canonical lowercase CLI name, e.g. `freebsd-pkg`) and
  `all()`.

### Security helpers (`security.blood`)

- `sanitize_stderr(raw, max_bytes) -> str` and
  `sanitize_stderr_default(raw)` (64 KiB cap). Strips ANSI CSI/OSC/
  DCS/string/charset/single-char escapes, C0 controls except tab and
  newline, DEL, C1 controls, and bidi marks/overrides; redacts
  `scheme://userinfo@` to `scheme://[REDACTED]@` for every scheme;
  truncates on a UTF-8 boundary to `max_bytes` with a
  `\n...[truncated]` marker when content is dropped (a cap smaller
  than the marker yields a clean marker-less prefix).
- `is_non_global_ipv4(ip: [u8; 4]) -> bool`: `0.0.0.0/8`,
  `10.0.0.0/8`, `100.64.0.0/10`, `127.0.0.0/8`, `169.254.0.0/16`,
  `172.16.0.0/12`, `192.0.0.0/24`, `192.0.2.0/24`, `192.88.99.0/24`,
  `192.168.0.0/16`, `198.18.0.0/15`, `198.51.100.0/24`,
  `203.0.113.0/24`, `224.0.0.0/4`, `240.0.0.0/4`.
- `is_non_global_ipv6(ip: [u8; 16]) -> bool`: `::/96` (incl. `::`,
  `::1`), IPv4-mapped `::ffff:0:0/96` (delegated to the IPv4 check),
  `64:ff9b::/96`, `64:ff9b:1::/48`, `100::/64`, `2001::/32`,
  `2001:2::/48`, `2001:db8::/32`, `2002::/16`, `fc00::/7`,
  `fe80::/10`, `ff00::/8`.
- `is_blocked_hostname(host) -> bool`: localhost names
  (case-folded, trailing dots and brackets stripped), `*.local`,
  `*.internal`, and IP literals (strict, `::`-compressed/mapped IPv6,
  and loose IPv4 forms) in non-global ranges. Literal-only: no DNS.
- `is_localhost_hostname(host) -> bool`: the Rust reference's exact
  localhost predicate.
- `validate_https_url(url) -> str fails { OspmError }`: returns the
  URL unchanged when it is a credential-free `https://` URL with a
  valid optional `:port` and a public host; fails `InvalidUrl` for
  shape/credential problems and `BlockedHost` for blocked hosts.
  Note the scope boundary: a public *name* that merely resolves to a
  private address is not caught here — backends must resolve and
  check addresses with `is_non_global_ipv4`/`is_non_global_ipv6`
  (as the Rust archives backend does with its pinned resolver).

## Develop

```sh
blood test lib/ospm/core
blood check lib/ospm/core
blood lint lib/ospm/core
```
