# neotales.linux.systemd

Manages systemd services and timers through `systemctl` and parses unit files.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/linux/systemd --name neotales.linux.systemd
```

## What you can do

**Test lifecycle calls without systemd.** The memory layer stores units and uses synthetic process IDs. 🛠️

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

**Use the host manager.** `Systemd.Live` needs `std.sys.Host` and reports `Unsupported` off Linux.

```blood
provide { std.sys.Host, neotales.linux.systemd.Systemd.Live } {
    neotales.linux.systemd.Systemd.start(.System, "myapp")?
}
```

System-scope installation usually needs elevated privileges. A failed `daemon-reload` removes the unit file written by the install call.

## Licence

[MIT](../../../LICENSE.md)
