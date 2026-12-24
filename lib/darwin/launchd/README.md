# neotales.darwin.launchd

macOS launchd management for Blood: build LaunchAgent/LaunchDaemon
job configurations, render them as property lists through
`neotales.darwin.plist`, install them, and drive `launchctl` —
behind a mockable service so the same code runs and is tested
deterministically on Linux, macOS, and Windows.

| Platform | Behavior |
| --- | --- |
| macOS | `Launchd.Live` runs `/bin/launchctl` via `neotales.exec` (argv only, never a shell, pinned minimal environment, 30 s timeout); plist files are written through `std.sys.Fs` |
| Linux / Windows | `Launchd.Live` reports `LaunchdError.Unsupported` for every operation except `is_available()` (which is `false` unless `/bin/launchctl` is an executable regular file on a macOS target) |

## Install

This package lives at `lib/darwin/launchd` in the `neotales/blood`
workspace (`package.blood` declares `neotales.darwin.launchd` 0.1.0,
depending on `neotales.darwin.plist` and `neotales.exec`). Consume it
from another Blood project with:

```sh
blood pkg add github:neotales/blood@v0.1.0 --path lib/darwin/launchd
```

All symbols live in the `neotales.darwin.launchd` namespace. Examples
below are written as a consumer in another namespace would write them.

## Wiring a service

Operations go through the `Launchd` service. Provide one layer at
the root (typically `main` or a test):

```blood
// Native launchctl. On Linux/Windows this layer reports
// LaunchdError.Unsupported instead of running anything.
provide { std.sys.Host, neotales.darwin.launchd.Launchd.Live } { ... }

// Deterministic in-memory launchd: identical validation and error
// shapes. Use it in tests and on any platform.
provide { neotales.darwin.launchd.Launchd.Memory } { ... }
```

## Examples

### 1. Build a job config and render its plist

`program_arguments` holds the arguments after `program`; when
`program` is `""`, `program_arguments` is the whole argv (its first
element is the executable) — or build the config from a full argv
with `LaunchdJobConfig.from_argv(label, argv)`. Optional fields are
omitted from the plist when `None`. Chain the `move` `with_*`
builders (`with_program`, `with_program_path` (the distinct plist `Program`
key), `with_arguments`, `with_working_directory`,
`with_env(key, value)` (replaces an existing key),
`with_run_at_load`, `with_keep_alive`,
`with_keep_alive_conditions` (dict-form `KeepAlive`),
`with_start_interval`, `with_calendar_interval`, `with_stdout_path`,
`with_stderr_path`, `with_user`, `with_group`, `with_disabled`,
`with_throttle_interval`, `with_process_type`) instead of setting
fields one by one; `LaunchdCalendarInterval.new().with_minute(0).with_hour(2)`
builds calendar entries (borrowed steps, since it is `Copy`). Free
`needs { Launchd }` helpers mirror every service operation.

```blood
pub fn worker_config() -> neotales.darwin.launchd.LaunchdJobConfig {
    neotales.darwin.launchd.LaunchdJobConfig.new("com.example.worker", "/usr/local/bin/worker")
        .with_arguments(["--serve"])
        .with_run_at_load(true)
        .with_keep_alive(true)
        .with_stdout_path("/var/log/worker.out")
}
// cfg.to_plist()?  -- a neotales.darwin.plist.PlistValue dictionary
// cfg.to_xml()?    -- the XML plist document, ready to write out
```

### 2. Install, inspect, and remove a job

`install_plist` writes `<label>.plist` under
`/Library/LaunchDaemons` (System) or, for per-user domains on the
`Live` layer, under the owning user's
`~/Library/LaunchAgents` (the `Memory` layer reports the shared
`/Library/LaunchAgents` path from `plist_path_for` instead), and
bootstraps it, returning the written path; if the bootstrap fails,
the just-written plist is rolled back (a previous plist at the
path is restored). `remove_plist` boots the job out (when loaded)
and removes the installed plist file, failing with `NotFound`
when no plist file is installed. Both refuse to replace a symlink
standing at the target path (`PermissionDenied`).

```blood
pub fn install_worker() -> str needs { neotales.darwin.launchd.Launchd } fails { neotales.darwin.launchd.LaunchdError } {
    neotales.darwin.launchd.Launchd.install_plist(.System, worker_config())
}

pub fn worker_status() -> neotales.darwin.launchd.LaunchdJobStatus needs { neotales.darwin.launchd.Launchd } fails { neotales.darwin.launchd.LaunchdError } {
    neotales.darwin.launchd.Launchd.status(.System, "com.example.worker")
}
```

### 3. Parse a plist back into a config

`LaunchdJobConfig.from_plist` reads a `neotales.darwin.plist` value
back into a validated config, and `LaunchdJobConfig.from_xml` does
the same directly from an XML document. Per `launchd.plist(5)`,
`Program` alone, `ProgramArguments` alone (`[0]` becomes
`program`), or both (with `Program` preserved distinctly as
`program_path`) are all accepted, as is dict-form `KeepAlive`
(`keep_alive_conditions`). Unknown keys are ignored;
wrongly-typed known keys fail with `InvalidInput`.

```blood
pub fn reload(xml: str) -> neotales.darwin.launchd.LaunchdJobConfig fails { neotales.darwin.launchd.LaunchdError } {
    neotales.darwin.launchd.LaunchdJobConfig.from_xml(xml)?
}
```

### 4. Parse `launchctl` output directly

```blood
pub fn listed() -> Vec<neotales.darwin.launchd.LaunchdJob> {
    neotales.darwin.launchd.parse_launchctl_list("PID  Status  Label\n4242  0  com.example.worker\n")
}
```

`parse_launchctl_list` parses `launchctl list` rows,
`parse_launchctl_domain_services` parses the `services = { ... }`
section of `launchctl print <domain>`, and
`parse_launchctl_print(label, text)` parses one service's print
output into a `LaunchdJobStatus` (top-level keys only; nested blocks
such as `environment = { ... }` are ignored).

## Domains and labels

`LaunchdDomain` is `System` (`system`), `Gui(uid)` (`gui/<uid>`),
and `User(uid)` (`user/<uid>`). `UserAgent` is the legacy symbolic
per-user domain (`"useragent"`): it is not a target `launchctl`
accepts, so the `Live` layer rejects it with `InvalidInput` —
pass `Gui(uid)` or `User(uid)` with a concrete uid. (The `Memory`
layer still accepts `UserAgent` as an opaque key.)

Labels are validated everywhere (`validate_label`): non-empty, at
most 256 bytes, `[A-Za-z0-9._-]` only, never starting with `-` or
`.`, never ending with `.`, never containing `..`. This rejects
`/`, whitespace, NUL, and any other character unsafe in a plist file
name or a `launchctl` target, with `LaunchdError.InvalidLabel`.

## Memory layer semantics

`Launchd.Memory` keeps jobs in a mutex-guarded list keyed by
(domain, label), applying the same validation as `Live`:

- `install_plist` upserts and bootstraps; a job with
  `RunAtLoad true` (or one later `kickstart`ed) reports running with
  a deterministic pid (the first started job gets `4242`, later
  starts increment, and `kickstart` with `kill` re-allocates);
  other loaded jobs report pid `None` / state `"waiting"`. A job
  that is `Disabled` never runs, even with `RunAtLoad` set.
  `disable` clears the pid (and `kickstart` then fails until the
  job is re-enabled); `list` returns jobs in installation order,
  preserved across removals.
- `bootstrap(domain, path)` loads by the label derived from the
  plist file name, creating a placeholder job when none is installed;
  bootstrapping an already-loaded job fails with `CommandFailed`.
- `kickstart` on a disabled job fails with `CommandFailed`;
  `bootout`/`status` on a job that is not loaded, and
  `remove_plist` on a job that is not installed, fail with
  `NotFound`. `list` simply returns only that domain's loaded jobs.

## Errors

Every failure is a `LaunchdError` (`Unsupported`, `NotFound`,
`PermissionDenied`, `InvalidLabel`, `InvalidInput(str)`,
`CommandFailed(str)`, `Timeout`, `LimitExceeded(str)`, `Io(str)`,
`Plist(PlistError)`). Messages are fixed generic reasons — labels,
paths, arguments, and captured output are never echoed (only an
exit code) — so an error value is always safe to log.
`LaunchdError.describe()` renders a short message. `Live` runs
`launchctl` with a cleared environment (`PATH` pinned to the
trusted directories, `LC_ALL=C`) and a 30 s timeout (`Timeout` on
expiry, `LimitExceeded` when captured output passes the capture
cap), and classifies only the first 4 KiB of `launchctl` **stderr**
(stdout is never consulted): exact permission phrases at a
diagnostic boundary become `PermissionDenied`, and exact
not-found phrases (`could not find service`, `service not found`,
`job not found`, `no such process`) become `NotFound`. Config
validation likewise enforces the `MAX_LAUNCHD_PLIST_BYTES`
(16 MiB) aggregate cap across every rendered string before any
plist is allocated. Path-like fields, `UserName`/`GroupName`, and
environment keys carrying control characters (including tabs), an
environment key containing `=` or `/` or whitespace, an account
name containing `/`, `:`, or whitespace, a leading `-` in any of
them, or an empty executable/`argv[0]` are all rejected with
`InvalidInput`.

## Testing

```sh
blood test lib/darwin/launchd
blood check
blood lint lib/darwin/launchd
```

The suite in `src/launchd_tests.blood` covers label validation,
domain targets and plist paths, config rendering and XML/binary
round-trips through `neotales.darwin.plist`, malformed-config and
malformed-plist rejections, all three `launchctl` output parsers,
the `Memory` layer end to end (install/status/list/enable/disable/
kickstart/bootout/bootstrap/remove, domain isolation), and asserts
that the `Live` layer reports `Unsupported` off macOS.

## API summary

| Symbol | Kind | Notes |
| --- | --- | --- |
| `LaunchdError` | enum | `Unsupported`, `NotFound`, `PermissionDenied`, `InvalidLabel`, `InvalidInput`, `CommandFailed`, `Timeout`, `LimitExceeded`, `Io`, `Plist`; `describe()` |
| `LaunchdDomain` | enum | `System`, `Gui(u32)`, `User(u32)`, legacy `UserAgent` (rejected by `Live`); `as_target()`, `service_target()` |
| `LaunchdJobConfig` | struct | `new(label, program)`, `from_argv(label, argv)`, chainable `with_*` builders (incl. `with_program_path`, `with_keep_alive_conditions`), `effective_argv()`, `program_name()`, `environment()`, `to_plist()`, `to_xml()`, `from_plist()`, `from_xml()`; `LaunchdCalendarInterval.new()` + `with_minute/hour/day/weekday/month` |
| `LaunchdCalendarInterval` / `ProcessType` / `KeepAliveValue` | struct / enums | `StartCalendarInterval` entry; `ProcessType` plist names; dict-form `KeepAlive` condition values |
| `LaunchdJob` / `LaunchdJobStatus` | struct | `list` rows; `label`, `pid`, `last_exit_status`, `running` (+ raw `state`, `"unknown"` when unreported) |
| `validate_label` / `is_valid_label` / `plist_path_for` / `plist_path_for_home` / `validate_plist_path` | fn | Label rules (fallible and bool); shared install path per domain; per-user `$HOME/Library/LaunchAgents` path; plist-path hygiene for `bootstrap` |
| `MAX_LABEL_BYTES` / `MAX_LAUNCHD_PLIST_BYTES` | const | 256-byte label cap; 16 MiB aggregate config cap |
| `parse_launchctl_list` / `parse_launchctl_domain_services` / `parse_launchctl_print` | fn | `launchctl` output parsers |
| `Launchd` | service | `is_available`, `bootstrap`, `bootout`, `kickstart`, `enable`, `disable`, `list`, `status`, `install_plist`, `remove_plist`; free `needs { Launchd }` helpers mirror these |
| `Launchd.Live` / `Launchd.Memory` | layers | Native `launchctl` (macOS) / deterministic in-memory |
| `is_macos` | fn | Compile-time target check behind `Live` |
