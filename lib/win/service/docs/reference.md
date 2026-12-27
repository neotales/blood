# neotales.win.service reference

The package wraps the Windows Service Control Manager. On Windows the C shim links `advapi32` and calls `OpenSCManagerW`, `CreateServiceW`, `OpenServiceW`, `StartServiceW`, `ControlService`, `DeleteService`, `QueryServiceStatusEx`, and `EnumServicesStatusExW`; on Linux and macOS a stub links instead and reports `ServiceError.UnsupportedPlatform`.

## Interface

- Service `ServiceManager` with layers `ServiceManager.Live` (needs `Sys`) and `ServiceManager.Memory`, plus methods `is_supported`, `install(cfg)`, `remove(name)`, `start(name)`, `stop(name)`, `query_status(name)`, and `list()`.
- Native free functions over `Sys`: `install(cfg)`, `remove(name)`, `start(name)`, `stop(name)`, `query_status(name)`, `list()`, and `is_available()`, plus the pure `is_supported()` target check.
- Types: `ServiceConfig` (with `new(name, binary_path)` and `auto(name, binary_path)`), `ServiceStatus`, `ServiceState` (with `code()`, `from_code()`, `is_running()`), and `StartType` (with `code()` and `from_code()`).

## Platform access

Pure Blood: name and binary-path validation, ASCII case-insensitive name matching, enum mappings, and the memory layer with its simulated lifecycle (synthetic pids from `4100`). OS calls: `Live` forwards every operation to the `advapi32` shim; installing, starting, stopping, and removing usually require elevation.

## Supported vs not yet supported

| Capability | Status |
| --- | --- |
| Install, remove, start, stop, query, and list services on Windows | Supported via `ServiceManager.Live` (elevation usually required) |
| All five start types (auto, manual, disabled, boot, system) | Supported |
| Deterministic tests on Linux and macOS | Supported via `ServiceManager.Memory` |
| SCM access off Windows | Not supported; fails with `ServiceError.UnsupportedPlatform` |
| Removing a running service on `Memory` | Not supported there (fails with `InvalidState`); the native SCM decides on `Live` |

## Types and errors

- `ServiceError` variants: `UnsupportedPlatform`, `NotFound`, `AlreadyExists`, `AccessDenied`, `InvalidState`, `InvalidName`, and `SystemError(i32)` carrying the Win32 code as a positive magnitude (`SystemError(2147483647)` marks a local packed-buffer, protocol, retry, or size-limit failure). `describe` returns a short message.
- `ServiceConfig` fields: `name`, `display_name` (`""` defaults to `name`), `binary_path`, `description` (`""` keeps the SCM default), `start_type` (`.Manual` by default), and `account` (`""` is LocalSystem).

Names that are empty, over 256 UTF-16 code units, whitespace-padded, or containing NUL, a control character, `/`, or `\` fail with `InvalidName`, as do non-absolute binary paths, `.` or `..` path segments, control characters, and embedded or unbalanced quotes.
