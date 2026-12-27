# neotales.ospm

Selects and dispatches to system and language package managers through one `Manager` type.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/ospm/facade --name neotales.ospm
```

## What you can do

**Build a command for a selected manager.** Manager backends construct argv vectors; the facade does not invoke a shell. 📦

```blood
pub fn curl_cmd() -> neotales.exec.Command fails { neotales.ospm.core.OspmError } {
    let pkg = neotales.ospm.core.PackageRef.from_strs("curl", .Some("8.5.0"))?
    neotales.ospm.Manager.Apt.install_command(pkg, neotales.ospm.core.InstallOptions.new())?
}
```

**Convert manager kinds.** `Archive` has no facade manager.

```blood
assert neotales.ospm.Manager.all().len() == 32u64
assert neotales.ospm.Manager.Apt.name() == "apt"
assert neotales.ospm.Manager.Apt.program() == "apt-get"
```

Archive download recipes belong to `neotales.ospm.archives`, not this facade.

## Licence

[MIT](../../../LICENSE.md)
