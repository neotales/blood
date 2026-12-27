# neotales.linux.systemd

Manages systemd services and timers through `systemctl` and `journalctl`, with a pure-Blood unit-file codec and `sd_notify` payload builder.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/linux/systemd --name neotales.linux.systemd
```

The package depends on `neotales.exec`. There is no C FFI, so it builds identically on Linux, macOS, and Windows; the `Live` layer reports `SystemdError.Unsupported` off Linux.

## What you can do

**Install, enable, and start a service.** Build a typed `ServiceUnitConfig`, install it, and the manager reloads itself. Unit names are canonicalized, so `myapp` and `myapp.service` address the same unit. 🛠️

```blood
pub fn deploy() -> () needs { neotales.linux.systemd.Systemd } fails { neotales.linux.systemd.SystemdError } {
    let cfg = neotales.linux.systemd.ServiceUnitConfig.new("/usr/bin/myapp --serve")
        .with_description("My Application")
        .with_after(["network.target"])
        .with_restart("on-failure")
        .with_restart_sec("5s")
        .with_wanted_by(["multi-user.target"])
    neotales.linux.systemd.Systemd.install_service(.System, "myapp", cfg)?
    neotales.linux.systemd.Systemd.enable(.System, "myapp")?
    neotales.linux.systemd.Systemd.start(.System, "myapp")?
}
```

**Query status, logs, and timers.** `status` returns a `UnitStatus`; `is_active` and `is_enabled` fail with `NotFound` for a missing unit rather than returning a benign `false`. 🔎

```blood
pub fn inspect() -> Vec<neotales.linux.systemd.TimerInfo> needs { neotales.linux.systemd.Systemd } fails { neotales.linux.systemd.SystemdError } {
    let st = neotales.linux.systemd.Systemd.status(.System, "myapp")?
    let active = neotales.linux.systemd.Systemd.is_active(.System, "myapp")?
    let logs = neotales.linux.systemd.Systemd.journal_logs(.System, "myapp", 20u64)?
    neotales.linux.systemd.Systemd.list_timers(.System, "")?
}
```

**Build and parse unit files without systemd.** `ServiceUnitConfig` and `TimerUnitConfig` render and parse round-trip, and raw text goes through `UnitFile.parse` and `UnitFile.render`. 📄

```blood
pub fn round_trip(text: str) -> () fails { neotales.linux.systemd.SystemdError } {
    let cfg = neotales.linux.systemd.ServiceUnitConfig.parse(text)?
    let rendered = neotales.linux.systemd.ServiceUnitConfig.render(cfg)?
    let file = neotales.linux.systemd.UnitFile.parse(rendered)?
    let again = neotales.linux.systemd.UnitFile.render(file)?
}
```

For wiring, recipes, and the platform reference, see the [recipes](docs/recipes.md) and the [reference](docs/reference.md).

## Licence

[MIT](../../../LICENSE.md)
