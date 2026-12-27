# neotales.linux.users

Looks up Linux users and groups and manages accounts through native libc calls and system commands.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/linux/users --name neotales.linux.users
```

Add `Dep { name: "neotales.linux.users", allow_ffi: true }`. The live layer can modify system accounts; use `LinuxUsers.Memory` in tests. Native operations are unsupported off Linux.

## What you can do 👥

**Read account records.** Provide the memory layer for deterministic tests on any platform.

```blood
provide { neotales.linux.users.LinuxUsers.Memory } {
    let user = neotales.linux.users.LinuxUsers.get_user_by_name("root")?
}
```

**Use the live account service.** Provide `std.sys.Host` for account files and command execution.

```blood
provide { std.sys.Host, neotales.linux.users.LinuxUsers.Live } {
    let groups = neotales.linux.users.LinuxUsers.list_groups()?
}
```

## Licence

[MIT](../../../LICENSE.md)
