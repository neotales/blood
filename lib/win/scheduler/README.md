# neotales.win.scheduler

Windows Task Scheduler access for Blood: create, delete, query, run,
enable/disable, and list scheduled tasks. Implemented in **pure Blood**
over Task Scheduler 2.0 XML plus `schtasks.exe` (driven through
`neotales.exec`) — no COM ABI, no C FFI — so the package builds
identically on Linux, macOS, and Windows, with a mockable service layer
for deterministic cross-platform tests.

| Platform | Behavior |
| --- | --- |
| Windows | Native `schtasks.exe` via the `Live` layer (needs `std.sys.Host` wired) |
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
(`<Task version="1.2" xmlns="http://schemas.microsoft.com/windows/2004/02/mit/task">`),
strictly XML-escaping every field. The `schtasks` builders wrap that
document (and plain verbs) in `neotales.exec.Command` values, and the
`Live` layer runs them and classifies the result. Query/list output is
parsed by the package's own CSV parser, keyed on the header row, so
locale-formatted timestamps and quoted fields survive intact.

Triggers map onto the 2.0 schema directly: `Daily` →
`CalendarTrigger`/`ScheduleByDay`, `Interval` → repeating
`TimeTrigger` (`<Interval>PT<n>M</Interval>`), `Once` → plain
`TimeTrigger`, `OnLogon` → `LogonTrigger`, `OnBoot` → `BootTrigger`.
Run level becomes the principal's `RunLevel` (`LeastPrivilege` /
`HighestAvailable`) under an `InteractiveToken` logon; `enabled`
becomes `Settings/Enabled`.

## Wiring a scheduler

Operations go through the `TaskScheduler` service. Provide one layer
at the root (typically `main` or a test):

```blood
// Native schtasks.exe. Needs std.sys.Process wired alongside; on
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
`create` overwrites an existing task of the same name (matching
`schtasks /Create /F`). It never spawns a process.

## Examples

### 1. Create a daily task

Datetimes are ISO 8601 local wall-clock strings,
`YYYY-MM-DDTHH:mm:ss` (seconds and a zone suffix optional). Names may
contain `\` folder separators, e.g. `"MyCompany\\Nightly"`.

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
    neotales.win.scheduler.TaskScheduler.create(spec)?
}
```

`TaskSpec.new(name, trigger, command)` builds the common case
(enabled, least-privilege, no description/args).

### 2. Render the XML yourself

`to_xml()` is pure and runs on every OS — useful for shipping task
definitions as files for a deployment step to import with
`schtasks /Create /XML <file>`.

```blood
let xml = spec.to_xml()?
assert xml.contains("<DaysInterval>1</DaysInterval>")
```

Every field is XML-escaped (`& < > " '`), and the spec is validated
first (see Errors), so the output is always a well-formed document.

### 3. Query, run, and toggle tasks

Names match ASCII case-insensitively, ignoring one leading `\`.
Missing tasks fail with `NotFound`.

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
`CommandFailed` natively, mirroring `schtasks /Run`).

### 4. List tasks by folder

`list("")` (or `"\\"`) walks the whole tree; a folder such as
`"MyCompany"` or `"\\MyCompany"` scopes to that folder (recursively).
On `Memory`, `"\\"` lists only top-level tasks.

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
values, handy for logging, dry-runs, or handing to your own runner:

```blood
let cmd = neotales.win.scheduler.create_command(spec)?
// cmd.program() == "schtasks.exe"
// cmd.get_args() == ["/Create", "/TN", name, "/XML", xml, "/F"]
let q = neotales.win.scheduler.query_command(name)?
// ["/Query", "/TN", name, "/V", "/FO", "CSV"]
```

Builders: `create_command`, `delete_command`, `query_command`,
`run_command`, `enable_command`, `disable_command`, `list_command`.
All validate their names/specs exactly like the service operations.

## Errors and validation

Every failure is a `SchedulerError` (`UnsupportedPlatform`, `NotFound`,
`AlreadyExists`, `AccessDenied`, `InvalidTaskName`, `InvalidSpec`,
`CommandFailed(str)`). `CommandFailed` carries only a short generic
reason (for example the `schtasks.exe` exit code) — captured output
and task arguments are never echoed into error values.
`SchedulerError.describe()` renders a one-line summary.

Validation runs before any XML is generated or command built, on
every layer and OS:

- **Names** (`InvalidTaskName`): non-empty, no leading/trailing `\`,
  and none of `: * ? " < > |` or control characters. Interior `\`
  (folders) is allowed.
- **Specs** (`InvalidSpec`): non-empty action command; no control
  characters in command/args/working-dir/description; trigger
  datetimes in `YYYY-MM-DDTHH:mm[:ss]` form with in-range fields;
  `days_interval` and `every_minutes` at least 1.

`AlreadyExists` exists for probe-then-create callers; `create` itself
overwrites (`/F`), it does not fail on an existing task.

On the native layer, `schtasks` failures are classified by message:
cannot-find → `NotFound`, access-denied → `AccessDenied`, anything
else → `CommandFailed` with the exit code. A missing `schtasks.exe`
(spawn failure) is `CommandFailed("schtasks.exe not found")`.

## Notes and limitations

- The XML travels to `schtasks /Create /XML` as a single argv element
  (no shell is involved). Very large specs are better shipped as
  files: write `spec.to_xml()` out and import it with your own
  `schtasks` invocation.
- The generated principal uses `InteractiveToken` logon type, so tasks
  run in the creator's interactive session semantics; use
  `HighestAvailable` when elevation-on-demand is required and the
  user is an administrator. Background/service-style principals
  (S4U, password) are out of scope.
- `next_run`/`last_run` on `Live` are schtasks' locale-formatted text,
  preserved verbatim by the CSV parser; only `Memory` reports ISO
  trigger times.

## Testing

```sh
blood test lib/win/scheduler
blood check lib/win/scheduler
blood lint lib/win/scheduler
```

The suite (`src/scheduler_tests.blood`) covers XML generation for every
trigger kind plus all-field escaping, spec/name/trigger validation,
`neotales.exec.Command` builder argv (program + full argument lists),
CSV parsing (verbose/plain/empty/quoted-comma/escaped-quote/error
output), the `TaskScheduler.Memory` lifecycle (create/query/run/
enable-gate/delete, folder listing, layer isolation), and
`UnsupportedPlatform` from `Live` off Windows. It never schedules a
real task, so it is safe in CI on every OS.

## API summary

| Symbol | Kind | Notes |
| --- | --- | --- |
| `SchedulerError` | enum | `UnsupportedPlatform`, `NotFound`, `AlreadyExists`, `AccessDenied`, `InvalidTaskName`, `InvalidSpec`, `CommandFailed(str)`; `describe()` is secret-free |
| `RunLevel` | enum | `LeastPrivilege`, `HighestAvailable`; `xml_name()` |
| `Trigger` | enum | `Daily { start_time, days_interval }`, `Interval { start_time, every_minutes }`, `OnLogon`, `OnBoot`, `Once { start_boundary }` |
| `TaskAction` | struct | `command`, `args`, `working_dir` |
| `TaskSpec` | struct | `name`, `description`, `trigger`, `action`, `run_level`, `enabled`; `new`, `to_xml()` |
| `TaskInfo` | struct | `name`, `status`, `next_run`, `last_run`, `last_result` |
| `TaskScheduler` | service | `is_supported`, `create`, `delete`, `query`, `run`, `set_enabled`, `list` |
| `TaskScheduler.Live` | layer | Native `schtasks.exe`; needs `std.sys.Process` wired alongside |
| `TaskScheduler.Memory` | layer | Deterministic in-memory scheduler (tests only) |
| `create_command` / `delete_command` / `query_command` / `run_command` / `enable_command` / `disable_command` / `list_command` | builders | Pure `neotales.exec.Command` constructors for `schtasks.exe` |
| `parse_query_csv(text)` | fn | Parses plain/verbose `schtasks /FO CSV` output into `TaskInfo` rows |
| `is_task_xml(xml)` / `is_supported()` | fns | Generated-document sanity check; compile-time Windows target check |

