# neotales.darwin.launchd

Builds, renders, installs, and manages macOS launchd jobs (LaunchAgents and LaunchDaemons) through property lists and `launchctl`.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/darwin/launchd --name neotales.darwin.launchd
```

The package depends on `neotales.darwin.plist` and `neotales.exec`. There is no C FFI; the `Live` layer reports `LaunchdError.Unsupported` off macOS.

## What you can do

**Define a job and render its plist.** `LaunchdJobConfig` builds the full job specification, and `to_xml` or `to_plist` renders it without touching the OS. 🧩

```blood
pub fn worker_config() -> neotales.darwin.launchd.LaunchdJobConfig {
    neotales.darwin.launchd.LaunchdJobConfig.new("com.example.worker", "/usr/local/bin/worker")
        .with_arguments(["--serve"])
        .with_run_at_load(true)
        .with_keep_alive(true)
}
```

**Install, bootstrap, and kickstart a job.** `install_plist` writes the plist file and bootstraps it, returning the path. `kickstart` with `kill: true` restarts a running instance. 🛠️

```blood
pub fn install_worker() -> str needs { neotales.darwin.launchd.Launchd } fails { neotales.darwin.launchd.LaunchdError } {
    neotales.darwin.launchd.Launchd.install_plist(.System, worker_config())?
}
```

**Parse a plist back into a typed config.** `from_xml` and `from_plist` round-trip `to_xml` and `to_plist`. `from_argv` builds a config from a plain argv vector. 📄

```blood
pub fn round_trip(cfg: neotales.darwin.launchd.LaunchdJobConfig) -> () fails { neotales.darwin.launchd.LaunchdError } {
    let xml = cfg.to_xml()?
    let back = neotales.darwin.launchd.LaunchdJobConfig.from_xml(xml)?
}
```

For wiring, recipes, and the platform reference, see the [recipes](docs/recipes.md) and the [reference](docs/reference.md).

## Licence

[MIT](../../../LICENSE.md)
