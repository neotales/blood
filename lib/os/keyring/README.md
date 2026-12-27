# neotales.os.keyring

One `(service, account)` secret API over the Windows Credential Manager, the Linux Secret Service, and the macOS Keychain, with an in-memory backend for tests.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/os/keyring --name neotales.os.keyring
```

External consumers need `allow_ffi: true` on `neotales.os.keyring` and on all three native dependencies: `neotales.win.cred`, `neotales.linux.libsecret`, and `neotales.darwin.keychain`.

## What you can do

**Wire a backend.** 🔑 `Keyring.Auto` dispatches on `std.os.target()` and needs all three native stores wired. Only the host store runs. `Keyring.Memory` gives deterministic behaviour on every platform.

```blood
provide { neotales.win.cred.WinCredStore.Memory, neotales.linux.libsecret.SecretStore.Memory, neotales.darwin.keychain.KeychainStore.Memory, neotales.os.keyring.Keyring.Auto } {
    neotales.os.keyring.set_text("com.myapp", "alice", "s3cr3t")?
}
```

**Store and read a text secret.** 🔐 Application code calls the `Keyring` service and never learns which native vault answered.

```blood
pub fn store_key() -> str needs { neotales.os.keyring.Keyring } fails { neotales.os.keyring.KeyringError } {
    neotales.os.keyring.set_text("com.myapp", "alice", "s3cr3t")?
    neotales.os.keyring.get_text("com.myapp", "alice")? ?? ""
}
```

**Store raw bytes and wipe them.** 🧹 `Secret` round trips byte secrets. Call `wipe()` when you finish with one.

```blood
pub fn store_blob() -> () needs { neotales.os.keyring.Keyring } fails { neotales.os.keyring.KeyringError } {
    neotales.os.keyring.set("com.myapp", "blob", [255u8, 0u8, 1u8])?
    let secret = neotales.os.keyring.Secret.from_vec(neotales.os.keyring.get("com.myapp", "blob")?)
    assert secret.to_text() == .None
    secret.wipe()
}
```

**List accounts and remove a secret.** 📋 `list()` returns entries without reading secret values.

```blood
pub fn my_accounts() -> Vec<str> needs { neotales.os.keyring.Keyring } fails { neotales.os.keyring.KeyringError } {
    let out: Vec<str> = []
    for entry in neotales.os.keyring.list(.Some("com.myapp"))? {
        out.push(entry.account.clone())
    }
    neotales.os.keyring.delete("com.myapp", "alice")?
    out
}
```

## Licence

[MIT](../../../LICENSE.md)
