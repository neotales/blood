# neotales.linux.systemd

Linux systemd service/timer management for Blood: query and drive
system and user units (`status`, `start`/`stop`/`restart`/`reload`,
`enable`/`disable`, `daemon-reload`), render and parse `.service` /
`.timer` unit files, install and remove unit files, read journals,
and send `sd_notify` readiness/watchdog notifications. Implemented
in **pure Blood** over `systemctl`/`journalctl` (driven through
`neotales.exec`) plus a strict unit-file codec and `sd_notify`
payload builder — no C FFI — so the package builds identically on
Linux, macOS, and Windows, with a mockable service layer for
deterministic cross-platform tests.

| Platform | Behavior |
| --- | --- |
| Linux (systemd) | Native `systemctl`/`journalctl` via the `Live` layer (needs `std.sys.Host` wired) |
| Linux (no systemd), macOS, Windows | `Live` reports `is_available(scope) == false` (no trusted executable `systemctl`, no `/run/systemd/system` for the system scope, or no reachable per-user bus for the user scope); every other operation fails with `SystemdError.Unsupported` before any command runs |

## Install

This package lives at `lib/linux/systemd` in the `neotales/blood`
workspace (`package.blood` declares `neotales.linux.systemd` 0.1.0
and depends on `neotales.exec`). Consume it from another Blood
project with:

```sh
blood pkg add github:neotales/blood@v0.1.0 --path lib/linux/systemd
```

All symbols live in the `neotales.linux.systemd` namespace. Examples
below are written as a consumer in another namespace would write
them.

## How it works

Operations go through the `Systemd` service, always scoped: pass
`SystemdScope.System` for the system manager (`--system`) or
`SystemdScope.User` for the per-user manager (`--user`). Unit names
are validated strictly (see Errors) and canonicalized — `"sshd"`
and `"sshd.service"` address the same unit — then handed to
`systemctl` as a single argv element (no shell anywhere).

The unit-file codec is the other half of the package.
`ServiceUnitConfig` / `TimerUnitConfig` render deterministically
(`[Unit]`, `[Service]`/`[Timer]`, `[Install]`, fixed key order,
`\n` endings) and parse back losslessly for the modeled keys;
unmodeled directives are preserved verbatim in the `extra_*` lists,
except that an `extra_*` line duplicating a modeled key is
rejected (it would silently override the typed field on re-parse).
Values are rendering-safe by construction: `Environment=` values
containing whitespace, quotes, or backslashes are double-quoted
with escapes, `%` specifier characters are escaped to `%%`, and
any value ending in a continuation backslash `\` is rejected
instead of swallowing the next directive. Parsing follows systemd
line rules: `#`/`;` comments (skipped even mid-continuation), `\`
continuations (odd trailing runs only), repeated list directives
accumulate (an empty value resets the list), and repeated scalars
keep the last value. One limitation: repeated `ExecStart=` lines
(legal for `Type=oneshot`) are not modeled — the last one wins.

`install_unit` writes the rendered content to
`/etc/systemd/system/<name>` (system scope) or
`$XDG_CONFIG_HOME/systemd/user/<name>` /
`~/.config/systemd/user/<name>` (user scope) and runs
`daemon-reload`; `install_service` / `install_timer` do the same
from a typed config (validated by its `render()` first), and free
`needs { Systemd }` helpers mirror every service operation.
`install_service` canonicalizes bare names to `.service` and
`install_timer` to `.timer` (a name carrying the wrong recognized
suffix is rejected, so a `[Timer]` can never land in a `.service`
file). Only a validated absolute `XDG_CONFIG_HOME`/`HOME` (no
`..`/control bytes) is used as a write base; an existing symlink
at the target path is refused (`AccessDenied`); if the
post-write `daemon-reload` fails, the just-written file is
removed again and the reload error returned. System-scope
installs usually need privileges — that surfaces as
`AccessDenied` from `systemctl` or from the file write.

## Wiring a manager

Provide one layer at the root (typically `main` or a test):

```blood
// Native systemctl/journalctl. Needs std.sys.Process, std.sys.Env,
// and std.sys.Fs (all bundled in std.sys.Host); off Linux this
// layer reports Unsupported.
provide { std.sys.Host, neotales.linux.systemd.Systemd.Live } { ... }

// Deterministic in-memory manager: identical validation and error
// shapes. Use it in tests and on any platform.
provide { neotales.linux.systemd.Systemd.Memory } { ... }
```

The `Memory` layer stores units per scope after `install_unit`,
starts them at synthetic pids from 4100, reports 16 MiB of memory
while active, keeps a synthetic journal (`"installed"`,
`"start …"`, `"reload …"`, …), and refuses to remove a running
unit (`InvalidState`). It never spawns a process. Lifecycle
semantics mirror `systemctl`: `start`/`stop` are no-op successes
in the target state, `restart` starts an inactive unit, and
`reload` of an inactive unit fails with `InvalidState`.

## Examples

### 1. Install and drive a service (memory layer)

```blood
pub fn deploy() -> () needs { neotales.linux.systemd.Systemd } fails { neotales.linux.systemd.SystemdError } {
    let cfg = neotales.linux.systemd.ServiceUnitConfig.new("/usr/bin/myapp --serve")
        .with_description("My Application")
        .with_after(["network.target"])
        .with_requires(["basic.target"])
        .with_restart("on-failure")
        .with_restart_sec("5s")
        .with_wanted_by(["multi-user.target"])
    neotales.linux.systemd.Systemd.install_service(.System, "myapp", cfg)?
    neotales.linux.systemd.Systemd.enable(.System, "myapp")?
    neotales.linux.systemd.Systemd.start(.System, "myapp")?
}
```

The identical body runs against `Live` on a systemd host. Typed
`install_service` / `install_timer` validate via `render()` before
anything is written; chain the `with_*` builders (`with_after`,
`with_requires`, `with_wants`, `with_exec_start`, `with_user`,
`with_env(key, value)`, `with_service_type`, …) instead of setting
fields one by one. `install_unit(scope, name, content)` remains
for raw or unmodeled unit text.

### 2. Render and parse unit files yourself

Rendering and parsing are pure — useful for shipping unit files to
a host through your own deployment path:

```blood
let cfg = neotales.linux.systemd.ServiceUnitConfig.new("/usr/bin/myapp --serve")
    .with_env("APP_MODE", "prod")
let text = cfg.render()?
assert text.contains("ExecStart=/usr/bin/myapp --serve")
let parsed = neotales.linux.systemd.ServiceUnitConfig.parse(text)?
assert parsed == cfg
```

`UnitFile.parse(text)` dispatches on the sections present
(`[Timer]` → timer, else `[Service]` → service) and
`UnitFile.render(file)` renders either variant back.

### 3. Define a timer

```blood
let timer = neotales.linux.systemd.TimerUnitConfig.new()
    .with_description("Nightly job")
    .with_on_calendar(["daily"])
    .with_persistent(true)
    .with_unit("nightly.service")
    .with_wanted_by(["timers.target"])
let text = timer.render()?
```

At least one trigger (`on_calendar`, `on_boot_sec`,
`on_unit_active_sec`, `on_unit_inactive_sec`, `on_active_sec`,
`on_startup_sec`, `on_clock_change`, or `on_timezone_change`) is
required.

### 4. Query status, properties, and journals

Missing units fail with `NotFound` — including on `Live`, where
`systemctl show` reports `LoadState=not-found`:

```blood
pub fn sshd_is_up() -> bool needs { neotales.linux.systemd.Systemd } fails { neotales.linux.systemd.SystemdError } {
    let st = neotales.linux.systemd.Systemd.status(.System, "sshd")?
    st.active_state.is_active()
}
```

`UnitStatus` carries `name`, `load_state`, `active_state`
(`UnitState`, including `maintenance`), `sub_state`, `description`,
`main_pid`, `memory_bytes`, `exec_main_status`, `unit_file_state`
(`UnitFileState`, including `linked`, `transient`, and `bad`), and
`result`. `show(scope, unit)` returns the full raw
`systemctl show` property map, `cat(scope, unit)` the unit file
content, and `journal_logs(scope, unit, lines)` the last `lines`
journal entries (`0` = all retained, sent to `journalctl` as
`-n all`).

### 5. List units with a glob pattern

```blood
pub fn timers() -> Vec<neotales.linux.systemd.UnitSummary> needs { neotales.linux.systemd.Systemd } fails { neotales.linux.systemd.SystemdError } {
    neotales.linux.systemd.Systemd.list_units(.System, "*.timer")?
}
```

`list_units` runs `systemctl list-units --all --plain --no-legend`
natively and parses it into `UnitSummary` rows
(`unit`/`load`/`active`/`sub`/`description` — the columns the
listing actually carries). Use `status` for the full per-unit
`UnitStatus` (pid, memory, enablement). The pattern is a glob
(`*`/`?`, any number of wildcards); `""` lists everything in the
scope. `list_timers(scope, pattern)` is the timer counterpart:
native rows parsed from `list-timers` on `Live`, synthesized rows
for installed `.timer` units on `Memory`.

### 6. Build commands and parse output without the service

The builders are pure `neotales.exec.Command` constructors
(`status_command`, `start_command`, …, `list_timers_command`,
`journal_logs_command`), handy for dry-runs or your own runner.
The parsers work on captured text from any source:

```blood
let show_text = "Id=sshd.service\\nLoadState=loaded\\nActiveState=active\\nSubState=running\\nMainPID=1234\\n"
let st = neotales.linux.systemd.parse_systemctl_show(show_text)
assert st.main_pid == 1234u64
let rows = neotales.linux.systemd.parse_systemctl_list("sshd.service loaded active running OpenSSH server\\n")
let timers = neotales.linux.systemd.parse_list_timers("<list-timers row>")
```

`parse_list_timers` reconstructs the `NEXT`/`LEFT`/`LAST`/`PASSED`
columns around the `left`/`ago` anchors `systemctl` prints, for
`list-timers --plain --no-legend` output.

### 7. Notify systemd (`sd_notify`)

Build payloads purely, then deliver them from a daemon:

```blood
let payload = neotales.linux.systemd.sd_notify_payloads([
    .Ready,
    .Status("Listening on 8080"),
])?
// "READY=1\nSTATUS=Listening on 8080"
```

```blood
pub fn serve() -> bool needs { std.sys.Env, std.sys.Process, std.sys.Fs } fails { neotales.linux.systemd.SystemdError } {
    neotales.linux.systemd.sd_notify_ready()?
}
```

The live helpers (`sd_notify`, `sd_notify_raw`, `sd_notify_ready`,
`sd_notify_watchdog`, `sd_notify_reloading`, `sd_notify_stopping`,
`sd_notify_status`) return `false` — sending nothing — when
`NOTIFY_SOCKET` is unset/empty or the build is not Linux, and
`true` once the datagram is handed off. Status text with a newline
or control character is rejected (`InvalidNotifyState`) so
interpolated text cannot forge extra assignments such as
`READY=1`. `parse_watchdog_usec(usec, pid, current_pid)` and
`watchdog_usec()` cover the `$WATCHDOG_USEC` side.

## Errors and validation

Every failure is a `SystemdError` (`Unsupported`, `NotFound`,
`AccessDenied`, `Unavailable`, `Timeout`, `InvalidUnitName`,
`InvalidUnitFile`, `InvalidState`, `InvalidNotifyState`,
`CommandFailed(str)`, `Io(str)`). `CommandFailed` carries only a
short generic reason (an exit code or a fixed phrase) and `Io`
only a fixed phrase — captured output and unit arguments are
never echoed into error values.
`SystemdError.describe()` renders a one-line summary.

Validation runs before any command is built, on every layer and
OS:

- **Unit names** (`InvalidUnitName`): non-empty, ≤ 256 bytes, not
  starting with `-` or `.`, and only `[A-Za-z0-9:_@.\-]` plus valid
  `\xHH` escapes (what `systemd-escape` produces). Path traversal
  (`../`), slashes, whitespace, control characters, a literal
  `..`, and glob characters are rejected, so a validated name is
  safe as one argv element and one path component. List patterns
  additionally allow `*`/`?` but never a leading `-`.
- **Unit files** (`InvalidUnitFile`): a service needs a non-empty
  (non-whitespace) `ExecStart`; `Type=`/`Restart=` must be systemd
  keywords (`Type=` includes `notify-reload`); unit references
  must be valid names; `Environment=` entries must be `KEY=VALUE`
  (values are quoted/escaped at render, `%` escaped to `%%`);
  extra lines must be `KEY=VALUE` and may not duplicate a modeled
  key; no value may contain control characters or end in a
  continuation backslash; installed content is capped at 1 MiB.
  A timer needs at least one trigger.
- **States** (`InvalidState`): `reload` of an inactive unit;
  removing a running unit on `Memory`.
- **`sd_notify`** (`InvalidNotifyState`): payload lines must be
  `KEY=VALUE` with a `[A-Z][A-Z0-9_]*` key, no empty lines or
  control characters (tab allowed), ≤ 64 KiB; `NOTIFY_SOCKET` must
  be a `/…` path (≤ 107 bytes) or a non-empty `@…` abstract name
  (≤ 108 bytes total — the `sockaddr_un.sun_path` limit).

On the native layer every helper run is hardened before it
spawns: the program is resolved from trusted absolute locations
(`/run/current-system/sw/bin/…`, `/usr/bin/…`, `/bin/…`,
`/usr/sbin/…`, `/sbin/…`), the child environment is cleared to
`PATH`, `LC_ALL=C`, `SYSTEMD_PAGER=cat`, `SYSTEMD_COLORS=0` (plus
a validated `XDG_RUNTIME_DIR` / `unix:path=` session-bus address
for `--user`, and a validated `NOTIFY_SOCKET`), mutating verbs
pass `--no-ask-password` and `--` before the unit, and a bounded
timeout applies (30 s for manager tools, 2 s for notify delivery;
expiry is `SystemdError.Timeout`). Failures are classified from
**stderr only** (first 64 KiB): `No files found`/`not found`/
not-loaded → `NotFound`, authentication/polkit → `AccessDenied`,
bus unreachable/not booted → `Unavailable`, anything else →
`CommandFailed` naming the tool and exit code. Stdout is never
consulted, so log text a failing command printed cannot spoof
the variant. Notify-helper failures classify socket problems as
`Unavailable`, never unit `NotFound`. `is-active` exit `3` is the
documented inactive answer (a missing unit or a bus failure is
an error, never `false`), and `is-enabled` is classified strictly
from its state word.

## Notes and limitations

- Delivery of `sd_notify` datagrams has no standard-library Unix
  socket send in Blood, so the live helper delegates to
  `systemd-notify` (always passed `--no-block`, available since
  systemd 246 — without it, systemd ≥ 256 delivers the datagram
  and then exits 1 on the notify barrier) and falls back to a
  short `python3` socket program when `systemd-notify` is absent.
  Payload construction and validation are pure Blood regardless.
  Known divergence: `Live.journal_logs` for a unit systemd has
  never seen returns the journalctl answer (`-- No entries --`,
  exit 0) whereas `Memory.journal_logs` fails `NotFound`.
- Not modeled: `mask`/`unmask`, `reset-failed`, `is-failed`,
  `list-unit-files`, `daemon-reexec`, and similar verbs (use the
  `*_command` builders and your own runner). The `Memory` layer
  cannot represent `static`/`masked`/`activating` units.
- `install_unit` writes only to this package's unit directories
  (`/etc/systemd/system`, `~/.config/systemd/user`); units shipped
  by the OS (`/usr/lib/systemd/system`) are managed with the plain
  lifecycle/enablement verbs, as with `systemctl` itself.
- `list_units` returns `UnitSummary` rows on both layers (the
  columns a listing actually carries); use `status`/`show` for
  pid/memory/enablement details.
- The `Memory` layer's synthetic journal lines and pids exist for
  deterministic tests; they are not a recording of real events.

## Testing

```sh
blood test lib/linux/systemd
blood check lib/linux/systemd
blood lint lib/linux/systemd
```

The suite (`src/systemd_tests.blood`) covers unit-name validation
and canonicalization (recognized type suffixes, `.timer` defaults,
typed-install mismatch rejection), the scope/state enums
(`maintenance`, `linked`, `transient`, `bad`), numeric-parser range
edges (`u64::MAX`, `i32::MIN`, signed-space rejection), multi-
wildcard glob matching, `.service` and `.timer` render/parse
round-trips plus rejection cases (trailing-backslash injection,
`Environment=` quoting/`%%` escaping, duplicate modeled
`extra_*` keys, all timer triggers), continuation/comment/reset
parsing semantics, `systemctl show`, `list-units`, and
`list-timers` parsers, command-builder argv (trusted program,
`--no-ask-password`, `--`, `-n all`), failure classification
(stderr-only, `No files found`, exit codes and state words),
D-Bus/runtime-dir and config-home validation, the 108-byte
abstract-socket cap, watchdog pid binding, the `Systemd.Memory`
lifecycle (install → status → start/reload/enable/restart/stop →
show/cat/journal → remove preserving installation order, scope
isolation, pattern listing), `sd_notify` payload formatting and
validation, the live notify helper's `NOTIFY_SOCKET` contract
(under `std.sys.Process.Test` no helper program is actually
executed — the argv construction is covered indirectly),
`Unsupported` from `Live` off Linux, and `Live` install/remove
plus symlink refusal against `MemFs` on Linux. It never touches
a real systemd manager, so it is safe in CI on every OS.

## API summary

| Symbol | Kind | Notes |
| --- | --- | --- |
| `SystemdError` | enum | `Unsupported`, `NotFound`, `AccessDenied`, `Unavailable`, `Timeout`, `InvalidUnitName`, `InvalidUnitFile`, `InvalidState`, `InvalidNotifyState`, `CommandFailed(str)`, `Io(str)`; `describe()` is secret-free |
| `SystemdScope` | enum | `System`, `User`; `flag()`, `as_str()` |
| `UnitState` | enum | `Active`, `Reloading`, `Inactive`, `Failed`, `Activating`, `Deactivating`, `Maintenance`, `Unknown`; `as_str()`, `from_str()`, `is_active()`, `is_word()` |
| `UnitFileState` | enum | `Enabled`, `Disabled`, `Static`, `Masked`, `Indirect`, `Generated`, `Linked`, `Transient`, `Bad`, `Unknown`; `as_str()`, `from_str()`, `is_enabled()` |
| `UnitStatus` | struct | `name`, `load_state`, `active_state`, `sub_state`, `description`, `main_pid`, `memory_bytes`, `exec_main_status`, `unit_file_state`, `result` |
| `UnitSummary` / `TimerInfo` | structs | Parsed `list-units` / `list-timers` rows |
| `ServiceUnitConfig` | struct | `new(exec_start)`, chainable `with_*` builders (incl. `with_requires`, `with_env`, `with_extra_*`), `render()`, `parse(text)` |
| `TimerUnitConfig` | struct | `new()`, chainable `with_*` builders, `render()`, `parse(text)` |
| `UnitFile` | enum | `.Service(cfg)` / `.Timer(cfg)`; `render()`, `parse(text)` |
| `Systemd` | service | `is_available`, `status`, `is_active`, `is_enabled`, lifecycle verbs, `daemon_reload`, `list_units` (`Vec<UnitSummary>`), `list_timers` (`Vec<TimerInfo>`), `show`, `cat`, `install_unit`, `install_service`, `install_timer`, `remove_unit`, `journal_logs`; free `needs { Systemd }` helpers mirror these |
| `Systemd.Live` | layer | Native `systemctl`/`journalctl`; needs `std.sys.Process` + `std.sys.Env` + `std.sys.Fs` |
| `Systemd.Memory` | layer | Deterministic in-memory manager (tests) |
| `validate_unit_name` / `is_valid_unit_name` / `canonical_unit_name` / `canonical_unit_name_with_suffix` | fns | Strict name checks and recognized-suffix-aware canonicalization |
| `parse_systemctl_show` / `parse_show_properties` / `parse_systemctl_list` / `parse_list_timers` | fns | Output parsers |
| `status_command` … `journal_logs_command`, `list_timers_command` | builders | Pure `neotales.exec.Command` constructors |
| `unit_file_path` / `unit_file_path_with_suffix` / `unit_file_dir` | fns | Installed-unit locations per scope |
| `NotifyKind`, `sd_notify_payload`, `sd_notify_payloads`, `validate_notify_state` | items | Pure `sd_notify` construction/validation |
| `sd_notify`, `sd_notify_raw`, `sd_notify_ready`, … | fns | Live delivery (`false` when not under systemd); needs `std.sys.Process` + `std.sys.Env` + `std.sys.Fs` |
| `parse_watchdog_usec` / `watchdog_usec` | fns | `$WATCHDOG_USEC` reading |
| `is_supported()` | fn | Compile-time Linux target check |
