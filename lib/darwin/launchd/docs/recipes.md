# neotales.darwin.launchd recipes

Provide `Launchd.Live` with `std.sys.Host` (which supplies `Process`, `Env`, and `Fs`) on macOS, or `Launchd.Memory` for deterministic tests on any platform. The `Live` layer rejects the legacy `.UserAgent` domain with `InvalidInput` because `launchctl` does not accept a `useragent` target; use `.Gui(uid)` or `.User(uid)` for a concrete target. The memory layer accepts every domain, including `.UserAgent`, as an opaque key.

## Build a job config with builders

`new(label, program)` plus `with_*` builders for arguments, environment, working directory, stdout and stderr paths, user and group, run-at-load, keep-alive, throttle interval, start interval, calendar interval, process type, and disabled state. Labels are validated against `[A-Za-z0-9._-]` at render and install time.

```blood
pub fn worker() -> neotales.darwin.launchd.LaunchdJobConfig {
    neotales.darwin.launchd.LaunchdJobConfig.new("com.example.worker", "/usr/local/bin/worker")
        .with_arguments(["--serve"])
        .with_env("APP_ENV", "prod")
        .with_stdout_path("/var/log/worker.out")
        .with_stderr_path("/var/log/worker.err")
        .with_run_at_load(true)
        .with_keep_alive(true)
}
```

## Render and parse plists

`to_plist` returns a `neotales.darwin.plist.PlistValue`; `to_xml` renders XML text. `from_plist` and `from_xml` parse back, preserving a distinct `Program` key when one is present.

```blood
pub fn render_round() -> () fails { neotales.darwin.launchd.LaunchdError } {
    let cfg = worker()
    let value = cfg.to_plist()?
    let back = neotales.darwin.launchd.LaunchdJobConfig.from_plist(value)?
    let xml = cfg.to_xml()?
    let back2 = neotales.darwin.launchd.LaunchdJobConfig.from_xml(xml)?
}
```

## Build from an argv vector

`from_argv(label, argv)` treats the first element as the executable. With `new(label, "")`, `program_arguments` itself is the argv vector.

```blood
pub fn from_argv() -> neotales.darwin.launchd.LaunchdJobConfig {
    neotales.darwin.launchd.LaunchdJobConfig.from_argv("com.example.echo", ["/bin/echo", "hi"])?
}
```

## Install a job and check its status

`install_plist` writes the file (at `plist_path_for` for `.System`, mirrored by the memory layer, and at `$HOME/Library/LaunchAgents/<label>.plist` under `Live` for per-user domains) and bootstraps it. On `Memory`, a `RunAtLoad` job (or one after `kickstart`) reports running with a deterministic pid starting at `4242`.

```blood
pub fn install_and_check() -> neotales.darwin.launchd.LaunchdJobStatus needs { neotales.darwin.launchd.Launchd } fails { neotales.darwin.launchd.LaunchdError } {
    let path = neotales.darwin.launchd.Launchd.install_plist(.System, worker())?
    neotales.darwin.launchd.Launchd.status(.System, "com.example.worker")?
}
```

## Bootstrap an existing plist file

`bootstrap(domain, plist_path)` loads a plist already on disk. Validate the path first with `validate_plist_path`.

```blood
pub fn load_existing() -> () needs { neotales.darwin.launchd.Launchd } fails { neotales.darwin.launchd.LaunchdError } {
    neotales.darwin.launchd.validate_plist_path("/Library/LaunchDaemons/com.example.worker.plist")?
    neotales.darwin.launchd.Launchd.bootstrap(.System, "/Library/LaunchDaemons/com.example.worker.plist")?
}
```

## Kickstart, enable, disable, and boot out

`bootout` unloads the job and fails with `NotFound` when it is not loaded. `remove_plist` boots the job out when loaded and removes the installed plist, failing with `NotFound` when no plist file is installed.

```blood
pub fn cycle() -> () needs { neotales.darwin.launchd.Launchd } fails { neotales.darwin.launchd.LaunchdError } {
    neotales.darwin.launchd.Launchd.kickstart(.Gui(501u32), "com.example.worker", true)?
    neotales.darwin.launchd.Launchd.disable(.Gui(501u32), "com.example.worker")?
    neotales.darwin.launchd.Launchd.enable(.Gui(501u32), "com.example.worker")?
    neotales.darwin.launchd.Launchd.bootout(.Gui(501u32), "com.example.worker")?
}
```

## List jobs and parse `launchctl` output

`list(domain)` returns `LaunchdJob` rows (label, pid, last exit status). The parsers `parse_launchctl_list`, `parse_launchctl_domain_services`, and `parse_launchctl_print(label, text)` decode captured `launchctl` output as pure Blood.

```blood
pub fn jobs() -> Vec<neotales.darwin.launchd.LaunchdJob> needs { neotales.darwin.launchd.Launchd } fails { neotales.darwin.launchd.LaunchdError } {
    neotales.darwin.launchd.Launchd.list(.System)?
}
```
