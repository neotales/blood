# neotales.win.cred

Read and manage Windows Credential Manager entries through a mockable Blood service.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/win/cred --name neotales.win.cred
```

FFI required: consumers must set allow_ffi: true; Windows links advapi32, other platforms use a stub.

## What you can do

- 🔐 Store, retrieve, enumerate, and remove credentials.
- 🧪 Use the memory layer for deterministic tests on every platform.

## Example

```blood
pub fn store_key() -> str needs { neotales.win.cred.WinCredStore } fails { neotales.win.cred.CredError } {
    neotales.win.cred.set_text("myapp/api-key", "alice", "s3cr3t")?
    let cred = neotales.win.cred.get("myapp/api-key")?
    let text = cred.secret_text() ?? ""
    cred.wipe()
    text
}
```

Prefer `get_text(target)` when possible; it wipes the intermediate credential copy. The Memory layer holds secrets in plain memory and is for tests/development only. Native Credential Manager access requires an interactive Windows logon session; other platforms return `UnsupportedPlatform`.

## Licence

Licensed under [MIT](../../../LICENSE.md).
