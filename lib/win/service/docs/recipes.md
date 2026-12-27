# neotales.win.service recipes

Provide `neotales.win.service.Sys` plus either `ServiceManager.Live` (native SCM) or `ServiceManager.Memory` (tests on any platform) at an authorized root. On Linux and macOS every live operation except the support probes fails with `ServiceError.UnsupportedPlatform`. The free `is_supported()` reports whether this build targets Windows; `ServiceManager.is_supported()` on `Live` reports whether the SCM probe succeeded.

## Install an auto-start service

`ServiceConfig.auto(name, binary_path)` sets `StartType.Auto`. Set `display_name`, `description`, `start_type` (`.Auto`, `.Manual`, `.Disabled`, `.Boot`, `.System`), and `account` (`""` is LocalSystem) when you need them. The binary path must be an absolute Windows path; an ambiguous unquoted spaced executable fails with `InvalidName`, so quote spaced paths.

```blood
pub fn install_app() -> () needs { neotales.win.service.ServiceManager } fails { neotales.win.service.ServiceError } {
    let config = neotales.win.service.ServiceConfig.auto("MyAppService", "\"C:\Program Files\MyApp\svc.exe\" --serve")
    neotales.win.service.ServiceManager.install(config)?
}
```

## Install with a manual start type

`ServiceConfig.new(name, binary_path)` defaults to `StartType.Manual`. Drivers use `.Boot` or `.System` start types with a boot-start driver binary.

```blood
pub fn install_manual() -> () needs { neotales.win.service.ServiceManager } fails { neotales.win.service.ServiceError } {
    let config = neotales.win.service.ServiceConfig {
        name: "MyAppService",
        display_name: "",
        binary_path: "C:\myapp\svc.exe",
        description: "My application service",
        start_type: .Manual,
        account: "",
    }
    neotales.win.service.ServiceManager.install(config)?
}
```

## Start and stop a service

Starting a running service or stopping a stopped one fails with `InvalidState` on the memory layer (and surfaces the SCM state on `Live`). A missing service fails with `NotFound`.

```blood
pub fn toggle() -> () needs { neotales.win.service.ServiceManager } fails { neotales.win.service.ServiceError } {
    neotales.win.service.ServiceManager.start("MyAppService")?
    neotales.win.service.ServiceManager.stop("MyAppService")?
}
```

## Query status and list services

`query_status` returns a `ServiceStatus` with `name`, `display_name` (falling back to the name when empty), `state`, and `pid`. `ServiceState` covers `.Stopped`, `.StartPending`, `.StopPending`, `.Running`, `.ContinuePending`, `.PausePending`, `.Paused`, and `.Unknown`, with `code()`, `from_code()`, and `is_running()`. `list` returns every installed service, in install order on `Memory`.

```blood
pub fn status() -> neotales.win.service.ServiceStatus needs { neotales.win.service.ServiceManager } fails { neotales.win.service.ServiceError } {
    neotales.win.service.ServiceManager.query_status("MyAppService")?
}
```

## Remove a service

`remove` marks the service for deletion. On the memory layer, removing a running service fails with `InvalidState`: stop it first. On `Live` the SCM applies its own rules.

```blood
pub fn uninstall() -> () needs { neotales.win.service.ServiceManager } fails { neotales.win.service.ServiceError } {
    neotales.win.service.ServiceManager.stop("MyAppService")?
    neotales.win.service.ServiceManager.remove("MyAppService")?
}
```

## Convert enums and call the native surface

`StartType.code()` and `from_code()` map to the SCM constants (`Auto` 2, `Manual` 3, `Disabled` 4, `Boot` 0, `System` 1). The free functions over `Sys` are `install(cfg)`, `remove(name)`, `start(name)`, `stop(name)`, `query_status(name)`, `list()`, and `is_available()`. Prefer the service methods so one call site works over either layer.

```blood
pub fn native() -> bool needs { neotales.win.service.Sys } {
    neotales.win.service.is_available()
}
```
