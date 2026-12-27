# neotales.linux.users recipes

Provide `LinuxUsers.Live` with `std.sys.Host` on Linux (the native `Sys` shim is package-private and wired by the layer itself), or `LinuxUsers.Memory` for tests on any platform. On the memory layer the current ids read as `1000`. On non-Linux every live operation fails with `LinuxUserError.Unsupported`.

## Look up a user by name or uid

`lookup_user` and `lookup_user_by_uid` return a `PasswdEntry` with `name`, `uid`, `gid`, `gecos`, `home_dir`, and `shell`. A missing name fails with `NotFound`.

```blood
pub fn who(uid: u32) -> neotales.linux.users.PasswdEntry needs { neotales.linux.users.LinuxUsers } fails { neotales.linux.users.LinuxUserError } {
    neotales.linux.users.lookup_user_by_uid(uid)?
}
```

## List users and groups

`list_users` returns every passwd entry in database order on `Live` and creation order on `Memory`. `GroupEntry` carries `name`, `gid`, and supplementary `members`.

```blood
pub fn all_groups() -> Vec<neotales.linux.users.GroupEntry> needs { neotales.linux.users.LinuxUsers } fails { neotales.linux.users.LinuxUserError } {
    neotales.linux.users.list_groups()?
}
```

## Read the current process ids

`current_uid`, `current_euid`, `current_gid`, and `current_egid` fail with `LinuxUserError` when the backend cannot report them. All four read as `1000` on the memory layer.

```blood
pub fn effective() -> u32 needs { neotales.linux.users.LinuxUsers } fails { neotales.linux.users.LinuxUserError } {
    neotales.linux.users.current_euid()?
}
```

## Create a group

`CreateGroupOptions.new(name)` with `with_gid` and `with_system` (`groupadd -r`) builders. A duplicate name or gid fails with `AlreadyExists`.

```blood
pub fn make_group() -> neotales.linux.users.GroupEntry needs { neotales.linux.users.LinuxUsers } fails { neotales.linux.users.LinuxUserError } {
    let opts = neotales.linux.users.CreateGroupOptions.new("deploy").with_system(false)
    neotales.linux.users.create_group(opts)?
}
```

## Create a user

`CreateUserOptions.new(name)` plus builders for uid, gid, primary group, home directory, shell, comment, home creation, system account, and supplementary groups. Creating requires root on `Live`.

```blood
pub fn make_user() -> neotales.linux.users.PasswdEntry needs { neotales.linux.users.LinuxUsers } fails { neotales.linux.users.LinuxUserError } {
    let opts = neotales.linux.users.CreateUserOptions.new("deploy")
        .with_group("deploy")
        .with_home_dir("/home/deploy")
        .with_shell("/bin/bash")
        .with_create_home(true)
    neotales.linux.users.create_user(opts)?
}
```

## Manage group membership

`add_user_to_group` and `remove_user_from_group` fail with `NotFound` when the user, group, or membership is missing, and `AlreadyExists` when the user is already a member.

```blood
pub fn grant() -> () needs { neotales.linux.users.LinuxUsers } fails { neotales.linux.users.LinuxUserError } {
    neotales.linux.users.add_user_to_group("deploy", "sudo")?
    neotales.linux.users.remove_user_from_group("deploy", "sudo")?
}
```

## Delete a user or group

`delete_user(name, remove_home)` mirrors `userdel` (with home removal when asked). Both deletions fail with `NotFound` when missing.

```blood
pub fn retire() -> () needs { neotales.linux.users.LinuxUsers } fails { neotales.linux.users.LinuxUserError } {
    neotales.linux.users.delete_user("deploy", false)?
    neotales.linux.users.delete_group("deploy")?
}
```

## Validate names before calling

`validate_name`, `validate_lookup_name`, `is_valid_name`, `is_valid_username`, `is_valid_groupname`, and `is_valid_lookup_name` apply the strict POSIX-style rules without touching the database.

```blood
pub fn check(name: str) -> bool {
    neotales.linux.users.is_valid_username(name)
}
```
