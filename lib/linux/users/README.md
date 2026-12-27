# neotales.linux.users

Looks up Linux users and groups through libc, parses `/etc/passwd` and `/etc/group`, and manages accounts through `useradd`, `usermod`, `userdel`, `groupadd`, and `groupdel`.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/linux/users --name neotales.linux.users
```

Add `Dep { name: "neotales.linux.users", allow_ffi: true }` to enable the native C shim, and depend on `neotales.exec` for the account commands. The live layer can modify system accounts; use `LinuxUsers.Memory` in tests.

## What you can do

**Look up users and groups by name or id.** Native lookups use `getpwuid_r`, `getpwnam_r`, `getgrgid_r`, `getgrnam_r`, and `getgrouplist`. The memory layer answers with the same shapes on any platform. 👥

```blood
provide { neotales.linux.users.LinuxUsers.Memory } {
    let root = neotales.linux.users.lookup_user("root")?
    let groups = neotales.linux.users.user_groups("root")?
}
```

**Create users and groups with typed options.** `CreateUserOptions` and `CreateGroupOptions` carry uid, gid, home, shell, comment, system-account, and supplementary-group choices. 🛠️

```blood
pub fn add_work() -> () needs { neotales.linux.users.LinuxUsers } fails { neotales.linux.users.LinuxUserError } {
    let opts = neotales.linux.users.CreateUserOptions.new("deploy")
        .with_create_home(true)
        .with_shell("/bin/bash")
        .with_groups(["sudo"])
    neotales.linux.users.create_user(opts)?
}
```

**Parse passwd and group records as text.** `parse_passwd` and `parse_group` are pure Blood, so a saved snapshot parses without libc. 📄

```blood
pub fn from_snapshot(passwd_text: str) -> Vec<neotales.linux.users.PasswdEntry> {
    neotales.linux.users.parse_passwd(passwd_text)?
}
```

For wiring, recipes, and the platform reference, see the [recipes](docs/recipes.md) and the [reference](docs/reference.md).

## Licence

[MIT](../../../LICENSE.md)
