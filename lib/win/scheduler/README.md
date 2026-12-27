# neotales.win.scheduler

Creates, queries, runs, and lists Windows scheduled tasks in pure Blood over Task Scheduler 2.0 XML and `schtasks.exe`, with an in-memory scheduler for tests.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/win/scheduler --name neotales.win.scheduler
```

The package depends on `neotales.exec`. It uses no COM ABI and no C FFI, so it builds identically on every OS; off Windows the `Live` layer reports `SchedulerError.UnsupportedPlatform`.

## What you can do

**Wire a scheduler for the host or for tests.** `TaskScheduler.Live` drives native `schtasks.exe`. `TaskScheduler.Memory` validates and stores tasks in memory, so the same tests run on Linux, macOS, and Windows. 🗓️

```blood
provide { std.sys.Host, neotales.win.scheduler.TaskScheduler.Live } {
    let supported = neotales.win.scheduler.is_supported()
}
```

**Create a daily task.** `force: true` overwrites an existing task with the same name (`schtasks /Create /F`); with `false` a duplicate fails with `AlreadyExists`. ⏰

```blood
pub fn schedule_nightly() -> () needs { neotales.win.scheduler.TaskScheduler } fails { neotales.win.scheduler.SchedulerError } {
    let spec = neotales.win.scheduler.TaskSpec {
        name: "MyCompany\NightlyJob",
        description: "Nightly sync",
        trigger: .Daily { start_time: "2026-01-01T02:00:00", days_interval: 1u32 },
        action: neotales.win.scheduler.TaskAction { command: "C:\myapp\job.exe", args: "--sync all", working_dir: "C:\myapp" },
        run_level: .LeastPrivilege,
        enabled: true,
    }
    neotales.win.scheduler.TaskScheduler.create(spec, true)?
}
```

**Query, run, and toggle tasks.** `query` returns a `TaskInfo`; `set_enabled` enables or disables in place. Task names match ASCII case-insensitively, ignoring one leading backslash. 🔎

```blood
pub fn control(name: str) -> neotales.win.scheduler.TaskInfo needs { neotales.win.scheduler.TaskScheduler } fails { neotales.win.scheduler.SchedulerError } {
    neotales.win.scheduler.TaskScheduler.run(name)?
    neotales.win.scheduler.TaskScheduler.set_enabled(name, false)?
    neotales.win.scheduler.TaskScheduler.query(name)?
}
```

For wiring, recipes, and the platform reference, see the [recipes](docs/recipes.md) and the [reference](docs/reference.md).

## Licence

[MIT](../../../LICENSE.md)
