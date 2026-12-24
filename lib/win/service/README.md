# neotales.win.service

Windows Service Control Manager (SCM) access for Blood: install, remove,
start, stop, query, and list Windows services through `advapi32`
(`OpenSCManagerW` / `CreateServiceW` / `OpenServiceW` / `StartServiceW` /
`ControlService` / `DeleteService` / `QueryServiceStatusEx` /
`EnumServicesStatusExW` / `ChangeServiceConfig2W` /
`CloseServiceHandle`), with a mockable service layer so the same code
runs and is tested deterministically on Linux, macOS, and Windows.

| Platform | Behavior |
| --- | --- |
| Windows | Native SCM via `c/win_svc_win.c` (linked against `advapi32`) |
| Linux / macOS | `c/win_svc_stub.c`: `is_supported()` / `is_available()` are `false`, other native calls fail with `ServiceError.UnsupportedPlatform` |

## Install

This package lives at `lib/win/service` in the `neotales/blood` workspace
(`package.blood` declares `neotales.win.service` 0.1.0). Consume it from
another Blood project with:

```sh
blood pkg add github:neotales/blood@v0.1.0 --path lib/win/service
```

Because the native layer is FFI, the dependency entry must allow it:

```blood
Dep { name: "neotales.win.service", allow_ffi: true }
```

All symbols live in the `neotales.win.service` namespace. Examples below
are written as a consumer in another namespace would write them.

## Wiring a manager

Operations go through the `ServiceManager` service. Provide one layer at
the root (typically `main` or a test):

```blood
// Native Windows SCM. On Linux/macOS this layer reports
// UnsupportedPlatform instead of touching any service database.
provide { neotales.win.service.Sys, neotales.win.service.ServiceManager.Live } { ... }

// Deterministic in-memory manager: identical validation and error
// shapes. Use it in tests and on any platform; it never mutates a
// host Windows SCM.
provide { neotales.win.service.ServiceManager.Memory } { ... }
```

The `Memory` layer simulates the lifecycle in a mutex-guarded list,
with every find/check/mutate done inside one lock hold: `start` marks
a service `Running` with the next synthetic pid from a monotonic
counter (starting at `4100`, never reused after a remove+reinstall),
`stop` returns it to `Stopped` with pid `0`. Unlike the native
SCM, it refuses to remove a running service (`InvalidState`) — stop it
first. This layer is for tests and development only; it installs
nothing on the host.

## Examples

### 1. Install a service

`ServiceConfig` names the service, its binary, and how the SCM treats
it. `binary_path` must be an absolute Windows executable path
(drive-absolute, UNC, or `\\?\` device path) with no `.`/`..`
segments or ASCII control characters. The install layer validates it
and normalizes it for `CreateServiceW` (CWE-428): a clean unquoted
executable containing spaces is auto-quoted, an already-quoted
executable passes through unchanged, and an ambiguous unquoted
spaced path followed by another executable argument is rejected —
quote the executable yourself in that case. An empty `display_name`
defaults to the service name, an empty `account` is LocalSystem, and a
non-empty `description` is applied with `ChangeServiceConfig2W`
(rolling the install back with `DeleteService` if that fails).
Installing requires elevation.

```blood
pub fn install_app() -> () needs { neotales.win.service.ServiceManager } fails { neotales.win.service.ServiceError } {
    let cfg = neotales.win.service.ServiceConfig {
        name: "MyAppService",
        display_name: "My App Service",
        binary_path: "\"C:\\Program Files\\MyApp\\svc.exe\" --serve",
        description: "My application service",
        start_type: .Auto,
        account: "",
    }
    neotales.win.service.ServiceManager.install(cfg)?
}
```

The constructors `ServiceConfig.new(name, binary_path)` (manual start)
and `ServiceConfig.auto(name, binary_path)` cover the common cases.

### 2. Start, stop, and query

Names match ASCII case-insensitively, as in the SCM. Starting a running
service (or stopping a stopped one) fails with `InvalidState`; unknown
names fail with `NotFound`.

```blood
pub fn bounce_app() -> neotales.win.service.ServiceStatus needs { neotales.win.service.ServiceManager } fails { neotales.win.service.ServiceError } {
    neotales.win.service.ServiceManager.stop("MyAppService")?
    neotales.win.service.ServiceManager.start("MyAppService")?
    neotales.win.service.ServiceManager.query_status("MyAppService")?
}
// state == .Running, pid != 0
```

`ServiceStatus` carries `name`, `display_name`, `state`
(`ServiceState`), and `pid` (`0` while stopped).

### 3. List every service

`list()` enumerates all Win32 services with their live state. On the
`Memory` layer rows come back in install order.

```blood
pub fn running_names() -> Vec<str> needs { neotales.win.service.ServiceManager } fails { neotales.win.service.ServiceError } {
    let out: Vec<str> = []
    for st in neotales.win.service.ServiceManager.list()? {
        if st.state.is_running() {
            out.push(st.name.clone())
        }
    }
    out
}
```

### 4. Remove a service

`remove` marks the service for deletion (`DeleteService`); the SCM
completes the deletion once the service stops. On the `Memory` layer,
removing a running service fails with `InvalidState`.

```blood
pub fn uninstall_app() -> () needs { neotales.win.service.ServiceManager } fails { neotales.win.service.ServiceError } {
    neotales.win.service.ServiceManager.remove("MyAppService")?
}
```

### 5. Probe support and talk to the native surface directly

`is_supported()` (free function) is a compile-time target check;
`ServiceManager.is_supported()` on `Live` additionally probes the SCM
and is always `true` on `Memory`. The free functions `install`,
`remove`, `start`, `stop`, `query_status`, and `list` in this namespace
are the native operations behind `Live`; they need
`neotales.win.service.Sys` provided. Most callers should prefer the
service above.

```blood
pub fn probe() -> bool needs { neotales.win.service.Sys } {
    neotales.win.service.is_supported() && neotales.win.service.is_available()
}
```

## Errors and validation

Every failure is a `ServiceError` (`UnsupportedPlatform`, `NotFound`,
`AlreadyExists`, `AccessDenied`, `InvalidState`, `InvalidName`,
`SystemError(i32)`). Errors never contain service names, binary paths,
or account names — `SystemError` carries only the numeric Win32 code
as a positive magnitude (a magnitude that does not fit `i32`
saturates to `2147483647`, which is also the code for local
packed-buffer/protocol failures detected on the Blood side) — so an
error value is safe to log. `ServiceError.describe()` renders a
short, secret-free message, and `std.Show` for `ServiceError`
delegates to it; `StartType`, `ServiceState`, and `ServiceStatus`
derive `std.Show`, and `ServiceConfig` has a manual `std.Show` that
redacts the account to its length.

Validation happens before any native call on every layer: names must
be non-empty, at most 256 UTF-16 code units (the Win32 limit counts
code units, not UTF-8 bytes), have no leading/trailing whitespace,
and be free of NUL, ASCII control characters, `/`, and `\`; the
binary path must be a valid absolute executable command line (see
above); display name, description, and account must be NUL-free.
Violations are `InvalidName`.

Start types mirror the Win32 `SERVICE_*_START` codes: `Boot` (0),
`System` (1), `Auto` (2), `Manual` (3, the demand-start default), and
`Disabled` (4). States mirror `SERVICE_STOPPED` (1) through
`SERVICE_PAUSED` (7), with `Unknown` for anything unnamed;
`StartType.code()` / `from_code()` and `ServiceState.code()` /
`from_code()` convert both ways.

## Elevation

Creating, starting, stopping, and deleting services requires an
elevated (administrator) token. Without one, native calls fail with
`AccessDenied`. Service *accounts* other than LocalSystem are named by
`ServiceConfig.account` only — this package never accepts or stores a
password, so password-protected accounts must be provisioned by other
means (for example `sc.exe config … password=` out of band).

## Testing

```sh
blood test lib/win/service
blood check lib/win/service
blood lint lib/win/service
```

The suite (`src/service_tests.blood`) exercises `ServiceManager.Memory`
end to end (install/query/list, start/stop state machine, already-exists,
not-found, invalid names, remove-while-running, layer isolation),
regression-tests the binary-path builder, UTF-16 name limit,
3-service remove order, synthetic-pid uniqueness, packed-buffer
parsers, `error_of` saturation, and `std.Show` redaction, and
asserts that the native surface and `Live` layer report
`UnsupportedPlatform` off Windows. It never installs a real service, so
it is safe in CI on every OS.

## API summary

| Symbol | Kind | Notes |
| --- | --- | --- |
| `ServiceError` | enum | `UnsupportedPlatform`, `NotFound`, `AlreadyExists`, `AccessDenied`, `InvalidState`, `InvalidName`, `SystemError(i32)` (positive magnitude; `2147483647` = protocol/saturation); `describe()` and `std.Show` are secret-free |
| `StartType` | enum | `Auto`, `Manual`, `Disabled`, `Boot`, `System`; `code()` / `from_code()` |
| `ServiceState` | enum | `Stopped`, `StartPending`, `StopPending`, `Running`, `ContinuePending`, `PausePending`, `Paused`, `Unknown`; `code()` / `from_code()` / `is_running()` |
| `ServiceConfig` | struct | `name`, `display_name`, `binary_path`, `description`, `start_type`, `account`; `new`, `auto`; manual `std.Show` redacts `account` |
| `ServiceStatus` | struct | `name`, `display_name`, `state`, `pid`; derived `std.Show` |
| `ServiceManager` | service | `is_supported`, `install`, `remove`, `start`, `stop`, `query_status`, `list` |
| `ServiceManager.Live` | layer | Native SCM; needs `Sys` provided alongside |
| `ServiceManager.Memory` | layer | Deterministic in-memory manager (tests only) |
| `is_supported()` | fn | Compile-time Windows target check, no wiring needed |
| `is_available()` / `install` / `remove` / `start` / `stop` / `query_status` / `list` | native fns | Direct `Sys` surface behind `Live` |
| `Sys` | extern service | The `blood_win_svc_*` C entry points; provide at an authorized root |
