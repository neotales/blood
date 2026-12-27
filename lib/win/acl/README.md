# neotales.win.acl

Reads and updates Windows filesystem DACLs, builds and parses SDDL text, and checks owner-only privacy, over a mockable `Acl` service.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/win/acl --name neotales.win.acl
```

Add `Dep { name: "neotales.win.acl", allow_ffi: true }` to enable the native C shim. On Windows the shim links `advapi32`; elsewhere it links a stub. The pure-Blood SDDL helpers work on every platform.

## What you can do

**Make a file private to its owner.** `set_owner_only` replaces the DACL with a protected one granting the current user and SYSTEM full control. Test on a copy first: this replaces the existing DACL. 🔐

```blood
provide { neotales.win.acl.Native, neotales.win.acl.Acl.Live } {
    neotales.win.acl.Acl.set_owner_only("C:\secret.txt")?
    assert neotales.win.acl.Acl.is_owner_only("C:\secret.txt")?
}
```

**Build and parse SDDL in pure Blood.** `Dacl.owner_only_sddl(sid)` renders the protected owner-only DACL text, `Dacl.from_sddl` parses it back, and `is_sddl_private` checks privacy without any OS call. 📄

```blood
pub fn build(uid: str) -> () fails { neotales.win.acl.AclError } {
    let text = neotales.win.acl.Dacl.owner_only_sddl(uid)?
    assert neotales.win.acl.is_sddl_private(text, uid)
    let dacl = neotales.win.acl.Dacl.from_sddl(text)?
}
```

**Round-trip descriptors in a mock store.** `AclStore` remembers full SDDL per path and applies the same builders and checks as the native wrappers, on any platform. 🧪

```blood
pub fn mock_round() -> () fails { neotales.win.acl.AclError } {
    let store = neotales.win.acl.AclStore.mock()
    store.set("C:\secret.txt", "O:S-1-5-21-1001G:S-1-5-21-513D:P(A;OICI;FA;;;WD)")?
    store.set_owner_only("C:\secret.txt", "S-1-5-21-1001")?
    assert store.is_owner_only("C:\secret.txt", "S-1-5-21-1001")?
}
```

For wiring, recipes, and the platform reference, see the [recipes](docs/recipes.md) and the [reference](docs/reference.md).

## Licence

[MIT](../../../LICENSE.md)
