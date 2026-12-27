# neotales.win.service

Installs, removes, starts, stops, queries, and lists Windows services through the Service Control Manager.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/win/service --name neotales.win.service
```

Add `Dep { name: "neotales.win.service", allow_ffi: true }` to enable the native C shim. On Windows the shim links `advapi32`; elsewhere it links a stub.

## What you can do

**Install a Windows service.** Native installation requires elevation. `ServiceConfig.auto` builds an auto-start config; plain `ServiceConfig.new` defaults to manual start. 🛠️

```blood
provide { neotales.win.service.Sys, neotales.win.service.ServiceManager.Live } {
    let config = neotales.win.service.ServiceConfig.auto("MyAppService", "\"C:\Program Files\MyApp\svc.exe\" --serve")
    neotales.win.service.ServiceManager.install(config)?
}
```

**Start, stop, and query services.** Service names match ASCII case-insensitively on every layer, mirroring SCM semantics. 🔎

```blood
pub fn control() -> neotales.win.service.ServiceStatus needs { neotales.win.service.ServiceManager } fails { neotales.win.service.ServiceError } {
    neotales.win.service.ServiceManager.start("MyAppService")?
    neotales.win.service.ServiceManager.query_status("MyAppService")?
}
```

**Test with the memory manager.** Start assigns a synthetic pid from a monotonic counter starting at `4100`; stop returns pid `0`. The memory layer refuses to remove a running service, unlike the native SCM. 🧪

```blood
provide { neotales.win.service.ServiceManager.Memory } {
    assert neotales.win.service.ServiceManager.is_supported()
}
```

For wiring, recipes, and the platform reference, see the [recipes](docs/recipes.md) and the [reference](docs/reference.md).

## Licence

[MIT](../../../LICENSE.md)
