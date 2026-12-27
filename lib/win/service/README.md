# neotales.win.service

Installs, starts, stops, queries, and removes Windows services through the Service Control Manager.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/win/service --name neotales.win.service
```

Add `Dep { name: "neotales.win.service", allow_ffi: true }` to enable the native C shim.

## What you can do

**Install a Windows service.** Native installation requires elevation. 🛠️

```blood
fn install_app() -> () needs { neotales.win.service.ServiceManager } fails { neotales.win.service.ServiceError } {
    let config = neotales.win.service.ServiceConfig.auto(
        "MyAppService", "\"C:\\Program Files\\MyApp\\svc.exe\" --serve")
    neotales.win.service.ServiceManager.install(config)?
}
```

Use `ServiceManager.Memory` for tests. The live layer changes the host service database; non-Windows native operations return `UnsupportedPlatform`.

## Licence

[MIT](../../../LICENSE.md)
