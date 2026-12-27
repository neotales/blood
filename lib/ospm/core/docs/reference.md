# neotales.ospm.core reference

Namespace `neotales.ospm.core`, package version 0.0.3, no dependencies.

## Types

| Type | Kind | Notes |
| --- | --- | --- |
| `PackageName` | struct, `Eq` | Validated name; construct with `PackageName.new`, test with `PackageName.is_valid`. Cap `MAX_PACKAGE_NAME_LEN` = 256 bytes. |
| `VersionSpec` | struct, `Eq` | Validated version spec; construct with `VersionSpec.new`. Cap `MAX_VERSION_SPEC_LEN` = 128 bytes. |
| `PackageRef` | struct, `Eq` | `name: PackageName`, `version: Option<VersionSpec>`. |
| `InstalledPackage` | struct, `Eq` | `name`, `version`, `source` (all `str`). |
| `SearchEntry` | struct, `Eq` | `name`, `version`, `description` (all `str`). |
| `InstallOptions` | struct, `Copy`, `Eq` | `allow_elevated` (false), `non_interactive` (true), `force` (false), `global` (false), `timeout_ms: u64` (0). |
| `RemoveOptions` | struct, `Copy`, `Eq` | `allow_elevated` (false), `non_interactive` (true), `purge` (false), `timeout_ms: u64` (0). |
| `ManagerKind` | enum, `Copy`, `Eq` | All 32 manager kinds plus `Archive`; see below. |

## ManagerKind values

`Apt`, `Pacman`, `Dnf`, `Yum`, `Apk`, `Zypper`, `Flatpak`, `Brew`, `MacPorts`, `FreeBsdPkg`, `FreeBsdPorts`, `Pkgin`, `Winget`, `Chocolatey`, `Scoop`, `Cargo`, `Uv`, `Pipx`, `Npm`, `Pnpm`, `Bun`, `Deno`, `Go`, `Dotnet`, `Gem`, `Composer`, `Cabal`, `Luarocks`, `Jbang`, `Mint`, `Mix`, `Rv`, `Archive`.

Helpers: `ManagerKind.all()`, `ManagerKind.as_str(kind)`, `ManagerKind.message(kind)`.

## OspmError variants

| Variant | Meaning |
| --- | --- |
| `InvalidPackageName` | A name failed `PackageName` validation. |
| `InvalidVersion` | A version spec failed `VersionSpec` validation. |
| `InvalidUrl` | A URL was not a well-formed `https://` URL, or carried credentials. |
| `BlockedHost` | A URL host was a blocked localhost name or a non-global IP literal. |
| `NotAvailable` | The requested manager or capability is not available here. |
| `NotFound` | The requested package was not found. |
| `PermissionDenied` | The operation needs privileges the caller does not have. |
| `CommandFailed { program, code, detail }` | A backend program exited non-zero; build with `OspmError.command_failed(program, code, detail)`. |
| `ChecksumMismatch` | Downloaded content did not match its expected checksum. |
| `IoError` | An underlying I/O operation failed. |
| `ParseError` | Backend output could not be parsed. |

Helpers: `OspmError.describe(err)` and `OspmError.message(err)`. Constant `MAX_ERROR_STDERR_BYTES` = 65536.

## Security helpers

| Function | Returns |
| --- | --- |
| `validate_https_url(url)` | The URL unchanged, or `OspmError.InvalidUrl` / `BlockedHost`. Cap `MAX_HTTPS_URL_LEN` = 8192. |
| `sanitize_stderr(raw, max_bytes)` | Sanitized, byte-capped text. |
| `sanitize_stderr_default(raw)` | Sanitized text capped at `MAX_ERROR_STDERR_BYTES`. |
| `is_localhost_hostname(host)` | Whether the host is a localhost name. |
| `is_blocked_hostname(host)` | Whether the host is blocked (localhost reading or non-global IP literal). |
| `is_non_global_ipv4(ip: [u8; 4])` | Whether the IPv4 literal is non-global. |
| `is_non_global_ipv6(ip: [u8; 16])` | Whether the IPv6 literal is non-global. |

## Supported vs not yet supported

| Supported | Not yet supported |
| --- | --- |
| Name and version validation with length caps (256 and 128 bytes) | Any process execution, network, or filesystem access (no `needs` effects at all) |
| HTTPS-only URL validation with host blocking | `http://` URLs: `validate_https_url` rejects every non-HTTPS scheme |
| Sanitizing backend stderr for logs | Parsing backend output: each backend package owns its own output format |
| `ManagerKind.Archive` as a kind value for download-based installs | A facade `Manager` for `Archive`: `neotales.ospm.Manager.from_kind(.Archive)` returns `.None` |
