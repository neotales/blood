# neotales.win.scheduler recipes

Provide `TaskScheduler.Live` with `std.sys.Host` (which supplies `Process`, `Env`, and `Fs`) on Windows, or `TaskScheduler.Memory` for tests on any platform. Off Windows `is_supported()` (a pure compile-time check) is `false` and every other live operation fails with `SchedulerError.UnsupportedPlatform` before any command runs. `Live.create` stages its XML in a private temp directory (`0700` dir, `0600` file) and removes it on every exit.

## Create a task from a typed spec

Build a `TaskSpec` with `name`, `description`, `trigger`, `action`, `run_level` (`.LeastPrivilege` or `.HighestAvailable`), and `enabled`, or use `TaskSpec.new(name, trigger, command)`. The action carries `command`, `args`, and `working_dir`.

```blood
pub fn nightly() -> () needs { neotales.win.scheduler.TaskScheduler } fails { neotales.win.scheduler.SchedulerError } {
    let spec = neotales.win.scheduler.TaskSpec.new("MyCompany\NightlyJob", .Daily { start_time: "2026-01-01T02:00:00", days_interval: 1u32 }, "C:\myapp\job.exe")
    neotales.win.scheduler.TaskScheduler.create(spec, true)?
}
```

## Render task XML

`TaskSpec.to_xml(spec)` renders Task Scheduler 2.0 XML text and `to_xml_utf16le_bom(spec)` renders the UTF-16LE-with-BOM bytes `schtasks /Create /XML` expects. `is_task_xml(xml)` sanity-checks text, and `to_xml_utf16le_bytes(text)` encodes arbitrary text the same way.

```blood
pub fn render(spec: neotales.win.scheduler.TaskSpec) -> () fails { neotales.win.scheduler.SchedulerError } {
    let xml = spec.to_xml()?
    let bytes = spec.to_xml_utf16le_bom()?
}
```

## Pick a trigger

Triggers: `.Daily { start_time, days_interval }` (at least 1), `.Weekly { start_time, weeks_interval, weekdays }` (non-empty, emitted Monday-first), `.Interval { start_time, every_minutes }` (1 to 44640), `.Once { start_boundary }`, `.OnLogon`, and `.OnBoot`. Datetimes are `YYYY-MM-DDTHH:MM:SS` text. Note the generated principal uses an interactive token, so an `OnBoot` task may not run pre-logon without an existing interactive session.

```blood
pub fn weekly() -> () needs { neotales.win.scheduler.TaskScheduler } fails { neotales.win.scheduler.SchedulerError } {
    let spec = neotales.win.scheduler.TaskSpec.new("Reports\WeekdayJob", .Weekly { start_time: "2026-01-05T09:00:00", weeks_interval: 1u32, weekdays: [.Monday, .Tuesday, .Wednesday, .Thursday, .Friday] }, "C:\myapp\job.exe")
    neotales.win.scheduler.TaskScheduler.create(spec, false)?
}
```

## Query a task

`query` returns `TaskInfo` with `name`, `status` (such as `Ready`, `Running`, or `Disabled`), `next_run`, `last_run`, and `last_result`. On `Memory`, `next_run` is the trigger start datetime (`""` for on-logon and on-boot) and `status` follows the enabled flag.

```blood
pub fn info(name: str) -> neotales.win.scheduler.TaskInfo needs { neotales.win.scheduler.TaskScheduler } fails { neotales.win.scheduler.SchedulerError } {
    neotales.win.scheduler.TaskScheduler.query(name)?
}
```

## Run, stop, enable, and disable

`run` on a disabled task fails with `InvalidSpec` on `Memory` (on `Live` a `schtasks /Run` failure collapses to `CommandFailed`; see the reference parity note). `stop` on `Memory` is a no-op success for an existing task. Missing tasks fail with `NotFound`.

```blood
pub fn cycle(name: str) -> () needs { neotales.win.scheduler.TaskScheduler } fails { neotales.win.scheduler.SchedulerError } {
    neotales.win.scheduler.TaskScheduler.run(name)?
    neotales.win.scheduler.TaskScheduler.stop(name)?
    neotales.win.scheduler.TaskScheduler.set_enabled(name, true)?
}
```

## List tasks by folder

`list(folder)` with `""` lists the whole tree, `"\\"` lists top-level tasks only, and any other folder lists recursively beneath it (a leading backslash is optional). On `Memory` the order is creation order. `parse_query_csv(text)` decodes `schtasks /Query /FO CSV` output as pure Blood.

```blood
pub fn top_level() -> Vec<neotales.win.scheduler.TaskInfo> needs { neotales.win.scheduler.TaskScheduler } fails { neotales.win.scheduler.SchedulerError } {
    neotales.win.scheduler.TaskScheduler.list("")?
}
```

## Build `schtasks` commands directly

The builders `create_command`, `create_from_xml_file_command`, `delete_command`, `query_command`, `run_command`, `stop_command`, `enable_command`, `disable_command`, and `list_command` return `neotales.exec.Command` values resolving `%SystemRoot%\System32\schtasks.exe` ahead of PATH, under a 30 second timeout. Use them when you need the raw command instead of the service.

```blood
pub fn build_list() -> neotales.exec.Command needs { std.sys.Env } fails { neotales.win.scheduler.SchedulerError } {
    neotales.win.scheduler.list_command("")?
}
```
