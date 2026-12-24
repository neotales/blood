# neotales.win.scheduler

Windows Task Scheduler access for Blood: create, delete, query, run,
stop, enable/disable, and list scheduled tasks. Implemented in **pure
Blood** over Task Scheduler 2.0 XML plus `schtasks.exe` (driven
through `neotales.exec`) — no COM ABI, no C FFI — so the package
builds identically on Linux, macOS, and Windows, with a mockable
service layer for deterministic cross-platform tests.

| Platform | Behavior |
| --- | --- |
| Windows | Native `schtasks.exe` via the `Live` layer (needs `std.sys.Host` wired: it provides `Process`, `Env`, and `Fs`) |
| Linux / macOS | `Live` reports `is_supported() == false`; every other operation fails with `SchedulerError.UnsupportedPlatform` before any command runs |

## Install

This package lives at `lib/win/scheduler` in the `neotales/blood`
workspace (`package.blood` declares `neotales.win.scheduler` 0.1.0 and
depends on `neotales.exec`). Consume it from another Blood project
with:

```sh
blood pkg add github:neotales/blood@v0.1.0 --path lib/win/scheduler
```

All symbols live in the `neotales.win.scheduler` namespace. Examples
below are written as a consumer in another namespace would write them.

## How it works

`TaskSpec` is the single source of truth. `TaskSpec.to_xml()` renders
it as a Task Scheduler 2.0 document
(`<Task version="1.2" xmlns="http://schemas.microsoft.com/windows/2004/02/mit/task">`,
declaring `encoding="UTF-8"` to match the returned `str`),
strictly XML-escaping every field and emitting no `<URI>` element, so
the document stays valid under any `/TN` name. The `schtasks`
builders wrap verbs in `neotales.exec.Command` values, and the `Live`
layer runs them and classifies the result. Query/list output is
parsed by the package's own CSV parser, keyed on the header row, so
locale-formatted timestamps and quoted fields survive intact;
repeated `"TaskName"` header rows between folder blocks are skipped,
the exit-0 `INFO: There are no scheduled tasks...` empty-folder
message parses as an empty list, and outputs over 16,384 rows are
rejected.

Encoding matters on disk: `schtasks /Create /XML <file>` expects a
**file path** containing **UTF-16LE with BOM** — never inline XML.
`TaskSpec.to_xml_utf16le_bom(spec)` produces exactly those bytes
(declaration switched to `UTF-16` to match), and `Live.create` stages
them in a private temp directory (`0700` dir, `0600` file, removed on
every exit) and passes the path. Never write `spec.to_xml()` to a
file as UTF-8 and hand it to `schtasks`: use the BOM helper (the
generic `to_xml_utf16le_bytes(text)` encoder is exported too).

Every native command resolves `%SystemRoot%\System32\schtasks.exe`
ahead of `PATH` (falling back to bare `schtasks.exe` only when
`%SystemRoot%` is unset or implausible), so a writable `PATH` entry
cannot shadow the scheduler binary, and runs under a 30-second
timeout (`SchedulerError.Timeout`).

Triggers map onto the 2.0 schema directly: `Daily` →
`CalendarTrigger`/`ScheduleByDay`, `Weekly` →
`CalendarTrigger`/`ScheduleByWeek` (`DaysOfWeek` full day names,
Monday-first, then `WeeksInterval`), `Interval` → repeating
`TimeTrigger` (`<Interval>PT<n>M</Interval>`, 1–44,640 minutes —
the schema's `PT1M`..`P31D`), `Once` → plain `TimeTrigger`,
`OnLogon` → `LogonTrigger`, `OnBoot` → `BootTrigger`.
Run level becomes the principal's `RunLevel` (`LeastPrivilege` /
`HighestAvailable`) under an `InteractiveToken` logon; `enabled`
becomes `Settings/Enabled`.

## Wiring a scheduler

Operations go through the `TaskScheduler` service. Provide one layer
at the root (typically `main` or a test):

```blood
// Native schtasks.exe. Needs std.sys.Host wired alongside (it
// provides std.sys.Process, std.sys.Env, and std.sys.Fs); on
// Linux/macOS this layer reports UnsupportedPlatform.
provide { std.sys.Host, neotales.win.scheduler.TaskScheduler.Live } { ... }

// Deterministic in-memory scheduler: identical validation and error
// shapes. Use it in tests and on any platform.
provide { neotales.win.scheduler.TaskScheduler.Memory } { ... }
```

The `Memory` layer keeps tasks in a mutex-guarded list and simulates
reporting: `status` is `"Ready"`/`"Disabled"` from the enabled flag,
`next_run` is the trigger's start datetime (`""` for on-logon/on-boot
triggers), and `run` records a synthetic `last_run` of `"run <n>"`.
`create(spec, force)` overwrites an existing task of the same name
only with `force: true` (matching `schtasks /Create /F`); with
`force: false` it fails with `AlreadyExists` on both layers. `stop`
succeeds as a no-op for an existing memory task. It never spawns a
process.

## Examples

### 1. Create a daily task

Datetimes are ISO 8601 local wall-clock strings,
`YYYY-MM-DDTHH:mm:ss` (seconds and a zone suffix optional). Names may
contain `\` folder separators, e.g. `"MyCompany\\Nightly"`, with one
optional leading `\`.

```blood
pub fn schedule_nightly() -> () needs { neotales.win.scheduler.TaskScheduler } fails { neotales.win.scheduler.SchedulerError } {
    let spec = neotales.win.scheduler.TaskSpec {
        name: "MyCompany\\NightlyJob",
        description: "Nightly sync",
        trigger: .Daily { start_time: "2026-01-01T02:00:00", days_interval: 1u32 },
        action: neotales.win.scheduler.TaskAction { command: "C:\\myapp\\job.exe", args: "--sync all", working_dir: "C:\\myapp" },
        run_level: .LeastPrivilege,
        enabled: true,
    }
    // force: true overwrites an existing task of the same name.
    neotales.win.scheduler.TaskScheduler.create(spec, true)?
}
```

`TaskSpec.new(name, trigger, command)` builds the common case
(enabled, least-privilege, no description/args).

### 2. Render the XML yourself

`to_xml()` is pure and runs on every OS — useful for shipping task
definitions as files for a deployment step to import with
`schtasks /Create /XML <file>`. For that file use the UTF-16LE+BOM
helper, not the UTF-8 string:

```blood
let xml = spec.to_xml()?
assert xml.contains("<DaysInterval>1</DaysInterval>")
let on_disk = spec.to_xml_utf16le_bom()? // write these bytes to the .xml file
```

Every field is XML-escaped (`& < > " '`), and the spec is validated
first (see Errors), so the output is always a well-formed document.

### 3. Query, run, and toggle tasks

Names match ASCII case-insensitively, ignoring one leading `\` — so
a `name` taken from `list()` output (which carries schtasks' leading
`\`) can be passed straight back to any operation. Missing tasks
fail with `NotFound`.

```blood
pub fn kick() -> neotales.win.scheduler.TaskInfo needs { neotales.win.scheduler.TaskScheduler } fails { neotales.win.scheduler.SchedulerError } {
    neotales.win.scheduler.TaskScheduler.run("MyCompany\\NightlyJob")?
    neotales.win.scheduler.TaskScheduler.query("\\mycompany\\nightlyjob")?
}
```

`TaskInfo` carries `name`, `status`, `next_run`, `last_run`, and
`last_result`. Native rows keep schtasks' leading `\` in `name` and its
locale-formatted time text; the memory layer reports the created name
and ISO trigger times (see the API summary).

To pause a task without deleting it, use `set_enabled(name, false)`;
running a disabled task fails (`InvalidSpec` on `Memory`,
`CommandFailed` natively, mirroring `schtasks /Run`). To stop a
running instance, use `stop(name)` (`schtasks /End`).

### 4. List tasks by folder

`list("")` walks the whole tree; `list("\\")` lists top-level tasks
only (identical on both layers); a folder such as `"MyCompany"` or
`"\\MyCompany"` lists that folder **recursively** (both layers filter
the same way — the native layer queries the whole tree and filters,
because a folder-scoped `schtasks /Query /TN` is non-recursive).

```blood
pub fn company_tasks() -> Vec<str> needs { neotales.win.scheduler.TaskScheduler } fails { neotales.win.scheduler.SchedulerError } {
    let out: Vec<str> = []
    for info in neotales.win.scheduler.TaskScheduler.list("MyCompany")? {
        out.push(info.name.clone())
    }
    out
}
```

### 5. Delete a task

```blood
pub fn unschedule() -> () needs { neotales.win.scheduler.TaskScheduler } fails { neotales.win.scheduler.SchedulerError } {
    neotales.win.scheduler.TaskScheduler.delete("MyCompany\\NightlyJob")?
}
```

### 6. Build commands without running them

The builders are pure functions returning `neotales.exec.Command`
values (they need `std.sys.Env` wired for System32 resolution),
handy for logging, dry-runs, or handing to your own runner:

```blood
let cmd = neotales.win.scheduler.create_from_xml_file_command(name, xml_path, true)?
// cmd.program() == "schtasks.exe" (or %SystemRoot%\System32\schtasks.exe)
// cmd.get_args() == ["/Create", "/TN", "\\MyCompany\\NightlyJob", "/XML", xml_path, "/F"]
let q = neotales.win.scheduler.query_command(name)?
// ["/Query", "/TN", "\\MyCompany\\NightlyJob", "/V", "/FO", "CSV"]
```

Builders: `create_command(spec, xml_path, force)`,
`create_from_xml_file_command(name, xml_path, force)`,
`delete_command`, `query_command`, `run_command`, `stop_command`,
`enable_command`, `disable_command`, `list_command`.
All validate their names/specs exactly like the service operations,
canonicalize `/TN` to one leading `\`, and carry the 30-second
timeout. Note `list_command(folder)` keeps schtasks' native
**non-recursive** folder scoping; the `list` service operation is the
recursive one.

## Errors and validation

Every failure is a `SchedulerError` (`UnsupportedPlatform`,
`NotFound`, `AlreadyExists`, `AccessDenied`, `InvalidTaskName`,
`InvalidSpec`, `CommandFailed(str)`, `Timeout`). `CommandFailed`
carries only a short generic reason (for example the `schtasks.exe`
exit code) — captured output and task arguments are never echoed
into error values. `SchedulerError.describe()` renders a one-line
summary.

Validation runs before any XML is generated or command built, on
every layer and OS:

- **Names** (`InvalidTaskName`): at most one optional leading `\`
  (a bare `"\\"` or doubled `"\\\\"` is rejected), no trailing `\`,
  no empty/`.`/`..` segments and no `\\` empty segments, no leading
  `-`, no `/`, no segment leading/trailing whitespace, none of
  `: * ? " < > |`, no control characters (including tab, DEL, and
  C1 controls), at most 260 characters. Interior `\` (folders) is
  allowed. Folders validate with the same rules (`""` and `"\\"`
  extras aside).
- **Specs** (`InvalidSpec`): non-empty action command; no forbidden
  controls in command/args/working-dir/description (tab allowed in
  XML text; DEL, C1 controls, and `U+FFFE`/`U+FFFF` rejected);
  trigger datetimes are real calendar dates in
  `YYYY-MM-DDTHH:mm[:ss]` form with an optional fraction/`Z`/`±HH:MM`
  suffix and nothing else (February 31 and non-leap February 29 are
  rejected); `days_interval`/`weeks_interval` at least 1,
  `every_minutes` in 1..=44,640, `Weekly.weekdays` non-empty.

On the native layer, `schtasks` failures are classified from a
bounded snippet (first 4 KiB of each stream; English-locale messages
only — on localized Windows, unrecognized failures collapse to
`CommandFailed` with the exit code): cannot-find → `NotFound` (except
on `/Create`, where it means the staged XML file is missing and stays
`CommandFailed`), access-denied → `AccessDenied`, already-exists on
an unforced create → `AlreadyExists`, anything else →
`CommandFailed` with the exit code. A missing `schtasks.exe`
(spawn failure) is `CommandFailed("schtasks.exe not found")`; a
timeout is `SchedulerError.Timeout`.

## Notes and limitations

- `Live.create` stages the XML itself: UTF-16LE with BOM in a private
  temp directory under `%LOCALAPPDATA%\neotales-win-scheduler`
  (falling back to `%TEMP%`/`%TMP%`/`%SystemRoot%\Temp`), `0700` dir
  and `0600` file, removed on every exit via `defer`. The file path
  never appears in error values. Callers staging XML themselves should
  use `TaskSpec.to_xml_utf16le_bom()` bytes with the same care.
- The generated principal uses `InteractiveToken` logon type, so tasks
  run in the creator's interactive session semantics; use
  `HighestAvailable` when elevation-on-demand is required and the
  user is an administrator. Background/service-style principals
  (S4U, password) are out of scope.
- **Boot triggers**: `OnBoot` fires before interactive logon, but the
  principal is `InteractiveToken` with no `<UserId>` — such a task
  needs an administrator-created registration and may not run
  pre-logon without an existing interactive session. Prefer `OnLogon`
  unless you have tested the boot path deliberately.
- `next_run`/`last_run` on `Live` are schtasks' locale-formatted text,
  preserved verbatim by the CSV parser; only `Memory` reports ISO
  trigger times. CSV output is decoded as UTF-8 (lossy): on Windows,
  `schtasks` emits the console codepage, so non-ASCII names/statuses
  may mojibake, and localized column headers may not parse
  (`CommandFailed`). This is a `schtasks.exe` limitation; there is no
  COM (`ITaskService`) backend.
- Running a disabled task: `Memory` rejects it with `InvalidSpec`
  before any state change; natively `schtasks /Run` fails and is
  classified `CommandFailed` with the exit code. Callers cannot rely
  on the variant matching across layers for this case.
- `SchedulerError.AlreadyExists` is raised by `create(spec, false)`
  when the name is taken (both layers); `create(spec, true)`
  overwrites and never raises it.

## Testing

```sh
blood test lib/win/scheduler
blood check lib/win/scheduler
blood lint lib/win/scheduler
```

The suite (`src/scheduler_tests.blood`) covers XML generation for
every trigger kind (including `Weekly`) plus all-field escaping,
UTF-16LE+BOM encoding (BOM, declaration alignment, surrogate pairs),
spec/name/trigger validation (traversal, switches, controls,
impossible dates, interval bounds), `parse_result_code` overflow
edges, `neotales.exec.Command` builder argv (program resolution,
canonical `/TN`, staged-file create, force on/off, stop), CSV parsing
(verbose/plain/repeated headers/`INFO:` empty/quoted commas,
newlines, escaped quotes, lone-`\r` rows, row cap, error output),
bounded output classification, the `TaskScheduler.Memory` lifecycle
(create/force/query/run/stop/enable-gate/delete order-preserving,
folder listing, leading-`\` round-trips, layer isolation), and
`UnsupportedPlatform` from `Live` off Windows. It never schedules a
real task, so it is safe in CI on every OS.

## API summary

| Symbol | Kind | Notes |
| --- | --- | --- |
| `SchedulerError` | enum | `UnsupportedPlatform`, `NotFound`, `AlreadyExists`, `AccessDenied`, `InvalidTaskName`, `InvalidSpec`, `CommandFailed(str)`, `Timeout`; `describe()` is secret-free |
| `RunLevel` | enum | `LeastPrivilege`, `HighestAvailable`; `xml_name()` |
| `Weekday` | enum | `Monday`..`Sunday`; `xml_name()` (full day names) |
| `Trigger` | enum | `Daily { start_time, days_interval }`, `Weekly { start_time, weeks_interval, weekdays }`, `Interval { start_time, every_minutes }`, `OnLogon`, `OnBoot`, `Once { start_boundary }` |
| `TaskAction` | struct | `command`, `args`, `working_dir` |
| `TaskSpec` | struct | `name`, `description`, `trigger`, `action`, `run_level`, `enabled`; `new`, `to_xml()` (UTF-8 `str`), `to_xml_utf16le_bom()` (bytes for `schtasks /Create /XML`) |
| `TaskInfo` | struct | `name`, `status`, `next_run`, `last_run`, `last_result` |
| `to_xml_utf16le_bytes(text)` | fn | UTF-16LE+BOM encoding of any text (surrogate pairs for astral planes) |
| `TaskScheduler` | service | `is_supported`, `create(spec, force)`, `delete`, `query`, `run`, `stop`, `set_enabled`, `list` |
| `TaskScheduler.Live` | layer | Native `schtasks.exe`; needs `std.sys.Host` (Process/Env/Fs) wired alongside |
| `TaskScheduler.Memory` | layer | Deterministic in-memory scheduler (tests only) |
| `create_command` / `create_from_xml_file_command` / `delete_command` / `query_command` / `run_command` / `stop_command` / `enable_command` / `disable_command` / `list_command` | builders | Pure `neotales.exec.Command` constructors for `schtasks.exe` (need `std.sys.Env`); create takes a staged XML *file path* |
| `parse_query_csv(text)` | fn | Parses plain/verbose `schtasks /FO CSV` output into `TaskInfo` rows (16,384-row cap) |
| `is_task_xml(xml)` / `is_supported()` | fns | Generated-document sanity check; compile-time Windows target check |
