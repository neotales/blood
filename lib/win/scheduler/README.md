# neotales.win.scheduler

Windows Task Scheduler access in pure Blood over Task Scheduler 2.0 XML and `schtasks.exe`, with an in-memory scheduler for tests on every platform.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/win/scheduler --name neotales.win.scheduler
```

The `Live` layer needs `std.sys.Host` wired alongside because it provides `Process`, `Env`, and `Fs`. Off Windows, `Live` reports `is_supported() == false` and other operations fail with `SchedulerError.UnsupportedPlatform` before any command runs.

## What you can do

**Wire a scheduler.** 🗓️ `TaskScheduler.Live` drives native `schtasks.exe`. `TaskScheduler.Memory` validates and stores tasks in memory, so the same tests run on Linux, macOS, and Windows.

```blood
provide { std.sys.Host, neotales.win.scheduler.TaskScheduler.Live } {
    let supported = neotales.win.scheduler.is_supported()
}
```

**Create a daily task.** ⏰ `force: true` overwrites an existing task with the same name.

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
    neotales.win.scheduler.TaskScheduler.create(spec, true)?
}
```

**Render the task XML yourself.** 📄 `to_xml()` returns Task Scheduler 2.0 XML, and `to_xml_utf16le_bom()` returns the bytes `schtasks.exe` imports.

```blood
let spec = neotales.win.scheduler.TaskSpec.new(
    "MyCompany\\NightlyJob",
    .Daily { start_time: "2026-01-01T02:00:00", days_interval: 1u32 },
    "C:\\myapp\\job.exe",
)
let xml = spec.to_xml()?
assert xml.contains("<DaysInterval>1</DaysInterval>")
let on_disk = spec.to_xml_utf16le_bom()?
```

**Query, run, and list tasks.** 🔎 Task names match case-insensitively when you query them.

```blood
pub fn kick() -> neotales.win.scheduler.TaskInfo needs { neotales.win.scheduler.TaskScheduler } fails { neotales.win.scheduler.SchedulerError } {
    neotales.win.scheduler.TaskScheduler.run("MyCompany\\NightlyJob")?
    neotales.win.scheduler.TaskScheduler.query("\\mycompany\\nightlyjob")?
}

pub fn company_tasks() -> Vec<str> needs { neotales.win.scheduler.TaskScheduler } fails { neotales.win.scheduler.SchedulerError } {
    let out: Vec<str> = []
    for info in neotales.win.scheduler.TaskScheduler.list("MyCompany")? {
        out.push(info.name.clone())
    }
    out
}
```

## Licence

[MIT](../../../LICENSE.md)
