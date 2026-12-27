# neotales.darwin.launchd

Build, render, and manage macOS launchd jobs through a mockable Blood service.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/darwin/launchd --name neotales.darwin.launchd
```

No FFI; the Live layer uses neotales.exec.

## What you can do

- 🧩 Create LaunchAgent and LaunchDaemon job configurations.
- 🛠️ Render plists and manage jobs through launchctl on macOS.

## Examples

```blood
pub fn worker_config() -> neotales.darwin.launchd.LaunchdJobConfig {
    neotales.darwin.launchd.LaunchdJobConfig.new("com.example.worker", "/usr/local/bin/worker")
        .with_arguments(["--serve"])
        .with_run_at_load(true)
        .with_keep_alive(true)
}
```

```blood
pub fn install_worker() -> str needs { neotales.darwin.launchd.Launchd } fails { neotales.darwin.launchd.LaunchdError } {
    neotales.darwin.launchd.Launchd.install_plist(.System, worker_config())
}
```

Provide `Launchd.Live` with `std.sys.Host` on macOS; use `Launchd.Memory` for deterministic tests. On other platforms the live layer reports `Unsupported`.

## Licence

Licensed under [MIT](../../../LICENSE.md).
