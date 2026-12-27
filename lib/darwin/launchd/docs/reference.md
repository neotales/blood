# neotales.darwin.launchd reference

The package manages launchd in pure Blood: typed job configs rendered through `neotales.darwin.plist`, plist files written to disk, and `launchctl` verbs run through `neotales.exec`. There is no C FFI. Off macOS the `Live` layer fails with `LaunchdError.Unsupported` before any command is built; `is_macos()` is a pure compile-time target check.

## Interface

- Service `Launchd` with layers `Launchd.Live` (needs `std.sys.Process`, `std.sys.Env`, `std.sys.Fs`) and `Launchd.Memory`, plus free helpers `bootstrap`, `bootout`, `kickstart`, `enable`, `disable`, `list`, `status`, `install_plist`, `remove_plist`, `is_available`, `is_macos()`, and `validate_plist_path(path)`.
- `LaunchdJobConfig` with `new(label, program)`, `from_argv(label, argv)`, `from_plist(value)`, `from_xml(xml)`, `to_plist()`, `to_xml()`, `effective_argv()`, `program_name()`, `environment(key)`, and `with_*` builders including `with_arguments`, `with_env`, `with_working_directory`, `with_stdout_path`, `with_stderr_path`, `with_user`, `with_group`, `with_run_at_load`, `with_keep_alive`, `with_keep_alive_conditions`, `with_start_interval`, `with_calendar_interval`, `with_throttle_interval`, `with_process_type`, `with_disabled`, `with_program`, and `with_program_path`.
- `LaunchdDomain` variants `.System`, `.UserAgent`, `.Gui(uid)`, and `.User(uid)`, with `as_target()` and `service_target(label)`; `plist_path_for(domain, label)` and `plist_path_for_home(domain, label, home)`; `validate_label` and `is_valid_label`; `LaunchdCalendarInterval` with `with_day`, `with_hour`, `with_minute`, `with_weekday`; `ProcessType` with `plist_name()` and `from_plist_name()`; `KeepAliveValue` (`.Bool(bool)`, `.String(str)`).

## Platform access

Pure Blood: config building, plist rendering and parsing (via `neotales.darwin.plist`), label and path validation, and the `launchctl` output parsers. OS calls: `Live` writes plist files and runs `bootstrap`, `bootout`, `kickstart`, `enable`, `disable`, `print`, and `list` through `launchctl` with a 30 second budget. Caps: `MAX_LABEL_BYTES` (256) and `MAX_LAUNCHD_PLIST_BYTES` (16 MiB).

## Supported vs not yet supported

| Capability | Status |
| --- | --- |
| Job configs, plist render and parse | Supported (pure Blood) |
| Install, bootstrap, bootout, kickstart, enable, disable, list, status on macOS | Supported via `Launchd.Live` |
| Deterministic tests on Linux and Windows | Supported via `Launchd.Memory` |
| The `.UserAgent` domain on `Live` | Not supported; rejected with `InvalidInput` (use `.Gui(uid)` or `.User(uid)`) |
| Any live operation off macOS | Not supported; fails with `LaunchdError.Unsupported` |

## Types and errors

- `LaunchdError` variants: `Unsupported`, `NotFound`, `PermissionDenied`, `InvalidLabel`, `InvalidInput(str)`, `CommandFailed(str)`, `Timeout`, `LimitExceeded(str)`, `Io(str)`, and `Plist(neotales.darwin.plist.PlistError)` for an underlying plist failure. Payload strings are short fixed reasons and never echo caller input. `describe` returns a short message.
- `LaunchdJob` fields: `label`, `pid` (`Option<u32>`), `last_exit_status`. `LaunchdJobStatus` fields: `label`, `pid`, `last_exit_status` (`Option<i32>`), `running`, and raw `state` text (`unknown` when unreported).

Labels that are empty, overlong, outside `[A-Za-z0-9._-]`, starting with `-` or `.`, ending with `.`, or containing `..` fail with `InvalidLabel`. Path and account fields with control bytes fail with `InvalidInput`.
