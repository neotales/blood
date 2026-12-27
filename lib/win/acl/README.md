# neotales.win.acl

Reads and updates Windows filesystem discretionary access control lists.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/win/acl --name neotales.win.acl
```

## What you can do

**Restrict a file to its owner.** This replaces its DACL, so test on a copy first. ✨

```blood
let store = neotales.win.acl.AclStore.mock()
store.set("C:\\secret.txt", "O:S-1-5-21-1001G:S-1-5-21-513D:P(A;OICI;FA;;;WD)")?
store.set_owner_only("C:\\secret.txt", "S-1-5-21-1001")?
assert store.is_owner_only("C:\\secret.txt", "S-1-5-21-1001")?
```

Set `allow_ffi: true` on this dependency. Native ACL operations are Windows-only; pure Blood SDDL helpers work on other platforms.

## Licence

[MIT](../../../LICENSE.md)
