# neotales.linux.systemd reference

The package manages the systemd user and system managers in pure Blood over `systemctl` and `journalctl` (via `neotales.exec`): lifecycle verbs, enablement, unit files, timers, journal access, and `sd_notify` datagrams. There is no C FFI; off Linux the `Live` layer fails with `SystemdError.Unsupported` before any command runs.

## Interface

- Service `Systemd` with layers `Systemd.Live` (needs `std.sys.Process`, `std.sys.Env`, `std.sys.Fs`) and `Systemd.Memory`, plus free helpers `status`, `is_active`, `is_enabled`, `start`, `stop`, `restart`, `reload`, `enable`, `disable`, `daemon_reload`, `list_units`, `list_timers`, `show`, `cat`, `install_unit`, `install_service`, `install_timer`, `remove_unit`, `journal_logs`, and `is_available(scope)`.
- Unit-file codec: `ServiceUnitConfig` (with `new(exec_start)` and `with_*` builders, `parse`, and `render`), `TimerUnitConfig` (with `new()` and `with_*` builders, `parse`, and `render`), and the `UnitFile` enum (`.Service(cfg)` or `.Timer(cfg)`) with `UnitFile.parse` and `UnitFile.render`.
- Notify: `NotifyKind` variants `.Ready`, `.Watchdog`, `.Reloading`, `.Stopping`, and `.Status(text)`, with `sd_notify`, `sd_notify_raw`, `sd_notify_payload`, `sd_notify_payloads`, `sd_notify_ready`, `sd_notify_watchdog`, `sd_notify_reloading`, `sd_notify_stopping`, `sd_notify_status`, `watchdog_usec()`, `validate_notify_state(state)`, and `parse_watchdog_usec(...)`.
- Name and parsing helpers: `validate_unit_name`, `is_valid_unit_name`, `canonical_unit_name`, `canonical_unit_name_with_suffix`, `parse_systemctl_list`, `parse_systemctl_show`, `parse_show_properties`, `parse_list_timers`, `is_supported()`, and the `*_command(scope, ...)` builders returning `neotales.exec.Command` values.

## Platform access

Pure Blood: the unit-file codec, name validation and canonicalization, `systemctl` output parsers, and `sd_notify` payload building. OS calls: `Systemd.Live` runs bounded `systemctl` and `journalctl` commands through `neotales.exec` (30 second timeout), writes unit files under the scope directory, and sends notify datagrams to `NOTIFY_SOCKET` (2 second delivery budget).

## Supported vs not yet supported

| Capability | Status |
| --- | --- |
| Service lifecycle, enablement, status, show, cat, list, timers, journal on Linux with systemd | Supported via `Systemd.Live` |
| Unit-file render and parse for `.service` and `.timer` files | Supported (pure Blood) |
| `sd_notify` payloads and delivery | Supported |
| Lifecycle calls without systemd (tests) | Supported via `Systemd.Memory` with synthetic pids from 4100 |
| Any live operation off Linux | Not supported; fails with `SystemdError.Unsupported` |

## Types and errors

- `SystemdError` variants: `Unsupported`, `NotFound`, `AccessDenied`, `Unavailable`, `Timeout`, `InvalidUnitName`, `InvalidUnitFile`, `InvalidState`, `InvalidNotifyState`, `CommandFailed(str)`, and `Io(str)`. Unit names over 256 bytes, starting with `-` or `.`, or containing whitespace, `/`, `..`, glob characters, or malformed escapes fail validation.
- `SystemdScope`: `.System` and `.User`, with `as_str()` and `flag()`. `UnitState`: `.Active`, `.Reloading`, `.Inactive`, `.Failed`, `.Activating`, `.Deactivating`, `.Maintenance`, `.Unknown`. `UnitFileState`: `.Enabled`, `.Disabled`, `.Static`, `.Masked`, `.Indirect`, `.Generated`, `.Linked`, `.Transient`, `.Bad`, `.Unknown`.
- `UnitStatus` fields: `name`, `load_state`, `active_state`, `sub_state`, `description`, `main_pid`, `memory_bytes`, `exec_main_status`, `unit_file_state`, and `result`. `UnitSummary` and `TimerInfo` mirror the `list-units` and `list-timers` columns.

A service with no `ExecStart`, an unknown `Type=` or `Restart=` value, a malformed `KEY=VALUE` line, or a timer with no trigger fails with `InvalidUnitFile` at render or parse time. On `Memory`, removing a running unit fails with `InvalidState`; stop it first.
