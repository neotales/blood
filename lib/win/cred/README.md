# neotales.win.cred

Reads, writes, enumerates, and deletes Windows Credential Manager entries through a mockable `WinCredStore` service.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/win/cred --name neotales.win.cred
```

Add `Dep { name: "neotales.win.cred", allow_ffi: true }` to enable the native C shim. On Windows the shim links `advapi32`; elsewhere it links a stub.

## What you can do

**Store and read a generic credential.** Prefer `get_text` when the secret is text: it wipes the intermediate credential copy. The `Memory` layer holds secrets in plain memory, so it is for tests only. 🔐

```blood
provide { neotales.win.cred.WinCredStore.Memory } {
    neotales.win.cred.set_text("myapp/api-key", "alice", "s3cr3t")?
    let text = neotales.win.cred.get_text("myapp/api-key")?
    assert text == .Some("s3cr3t")
}
```

**Handle typed credentials and binary secrets.** `Credential.generic` and `generic_text` build entries, `CredType` covers domain and certificate types, and `Persist` controls session, local-machine, or enterprise lifetime. 🔎

```blood
pub fn put() -> () needs { neotales.win.cred.WinCredStore } fails { neotales.win.cred.CredError } {
    let cred = neotales.win.cred.Credential.generic_text("svc/host", "u1", "generic")
    neotales.win.cred.WinCredStore.write(cred)?
    let back = neotales.win.cred.read("svc/host", .Generic)?
}
```

**Enumerate metadata without reading secrets.** `list` with a trailing-`*` prefix filter (or `.None` for everything) returns `CredentialMeta` rows only. 📂

```blood
pub fn names() -> Vec<neotales.win.cred.CredentialMeta> needs { neotales.win.cred.WinCredStore } fails { neotales.win.cred.CredError } {
    neotales.win.cred.list(.Some("myapp/*"))?
}
```

For wiring, recipes, and the platform reference, see the [recipes](docs/recipes.md) and the [reference](docs/reference.md).

## Licence

[MIT](../../../LICENSE.md)
