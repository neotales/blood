# neotales.linux.systemd recipes

Provide `Systemd.Live` with `std.sys.Host` (which supplies `Process`, `Env`, and `Fs`) on Linux, or `Systemd.Memory` for deterministic tests on any platform. `is_available(scope)` on `Live` probes for an executable `systemctl` at a trusted path plus `/run/systemd/system` (system scope) or a reachable per-user bus (user scope).

## Install a service from a typed config

`install_service` validates by rendering, writes the unit file, and reloads the manager. System-scope installs write `/etc/systemd/system` and usually need privileges; user-scope installs write under `~/.config/systemd/user`.

```blood
pub fn install_myapp() -> () needs { neotales.linux.systemd.Systemd } fails { neotales.linux.systemd.SystemdError } {
    let cfg = neotales.linux.systemd.ServiceUnitConfig.new("/usr/bin/myapp --serve")
        .with_description("My Application")
        .with_after(["network.target"])
        .with_wanted_by(["multi-user.target"])
    neotales.linux.systemd.Systemd.install_service(.System, "myapp", cfg)?
}
```

## Install a timer

`TimerUnitConfig` needs at least one trigger or `render` fails with `InvalidUnitFile`. `with_on_calendar` takes expressions such as `daily` or `Mon 03:00`.

```blood
pub fn install_timer() -> () needs { neotales.linux.systemd.Systemd } fails { neotales.linux.systemd.SystemdError } {
    let cfg = neotales.linux.systemd.TimerUnitConfig.new()
        .with_on_calendar(["daily"])
        .with_persistent(true)
        .with_unit("myapp.service")
        .with_wanted_by(["timers.target"])
    neotales.linux.systemd.Systemd.install_timer(.User, "myapp-daily", cfg)?
}
```

## Install raw unit text and remove it

`install_unit` canonicalizes the name (adding `.service` when there is no suffix, or `.timer` via the suffix-aware helpers). `remove_unit` deletes the file this package installed and reloads the manager.

```blood
pub fn raw(content: str) -> () needs { neotales.linux.systemd.Systemd } fails { neotales.linux.systemd.SystemdError } {
    neotales.linux.systemd.Systemd.install_unit(.User, "worker", content)?
    neotales.linux.systemd.Systemd.remove_unit(.User, "worker")?
}
```

## Run the lifecycle

`start` and `stop` succeed as no-ops when the unit is already in the target state, matching `systemctl`. `reload` of an inactive unit fails with `InvalidState`.

```blood
pub fn lifecycle() -> () needs { neotales.linux.systemd.Systemd } fails { neotales.linux.systemd.SystemdError } {
    neotales.linux.systemd.Systemd.start(.System, "myapp")?
    neotales.linux.systemd.Systemd.reload(.System, "myapp")?
    neotales.linux.systemd.Systemd.restart(.System, "myapp")?
    neotales.linux.systemd.Systemd.stop(.System, "myapp")?
    neotales.linux.systemd.Systemd.daemon_reload(.System)?
}
```

## List units and read properties

`list_units` takes a glob pattern (`""` for every unit). `show` returns every `systemctl show` property as a map, and `cat` returns the unit file content.

```blood
pub fn browse() -> Map<str, str> needs { neotales.linux.systemd.Systemd } fails { neotales.linux.systemd.SystemdError } {
    let units = neotales.linux.systemd.Systemd.list_units(.System, "myapp*")?
    let text = neotales.linux.systemd.Systemd.cat(.System, "myapp")?
    neotales.linux.systemd.Systemd.show(.System, "myapp")?
}
```

## Read journal logs

`journal_logs` with `lines == 0` returns every entry the source retains. On `Memory` the lines are the synthetic lifecycle log (`installed`, `started`, and so on).

```blood
pub fn logs() -> Vec<str> needs { neotales.linux.systemd.Systemd } fails { neotales.linux.systemd.SystemdError } {
    neotales.linux.systemd.Systemd.journal_logs(.System, "myapp", 50u64)?
}
```

## Send `sd_notify` from a service

The one-shot helpers need `std.sys.Env`, `std.sys.Process`, and `std.sys.Fs`. `sd_notify_payload` and `sd_notify_payloads` build payloads without sending. Status text is single-line: control characters and newlines are rejected so text cannot forge extra assignments.

```blood
pub fn signal_ready() -> bool needs { std.sys.Env, std.sys.Process, std.sys.Fs } fails { neotales.linux.systemd.SystemdError } {
    neotales.linux.systemd.sd_notify_ready()?
}

pub fn ping_watchdog() -> bool needs { std.sys.Env, std.sys.Process, std.sys.Fs } fails { neotales.linux.systemd.SystemdError } {
    neotales.linux.systemd.sd_notify_watchdog()?
}

pub fn payload() -> str fails { neotales.linux.systemd.SystemdError } {
    neotales.linux.systemd.sd_notify_payload(.Status("warming up"))?
}
```
