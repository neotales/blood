# neotales.os.keyring recipes

## Choose a layer

Native use wires all three stores plus `Auto` at the root. The off-platform `Live` layers are never called, because `Auto` only dispatches to the host store:

```blood
provide { neotales.win.cred.Sys, neotales.win.cred.WinCredStore.Live, neotales.linux.libsecret.Sys, neotales.linux.libsecret.SecretStore.Live, neotales.darwin.keychain.Sys, neotales.darwin.keychain.KeychainStore.Live, neotales.os.keyring.Keyring.Auto } {
    assert neotales.os.keyring.is_available()
}
```

For tests on any platform, use the three `.Memory` stores with `Auto`, or pin `Keyring.Memory` directly. `Keyring.Memory` enforces the same validation, limits, and error shapes, but secrets live in plain memory: tests and development only.

Use the explicit layers `Keyring.WinCred`, `Keyring.LibSecret`, or `Keyring.OsxKeychain` to pin one backend on any platform, for example to test one mapping deterministically.

## Store text and read it back

```blood
pub fn load_key() -> Option<str> needs { neotales.os.keyring.Keyring } fails { neotales.os.keyring.KeyringError } {
    neotales.os.keyring.set_text("com.myapp", "alice", "s3cr3t")?
    neotales.os.keyring.get_text("com.myapp", "alice")
}
```

`get_text` returns `.None` when no secret exists, but fails with `KeyringError` for other problems (locked, access denied, invalid input). `get` instead fails with `.NotFound` when nothing is stored. Use `get_text` when missing is a normal outcome.

## Store bytes and wipe

```blood
pub fn use_blob() -> u64 needs { neotales.os.keyring.Keyring } fails { neotales.os.keyring.KeyringError } {
    neotales.os.keyring.set("com.myapp", "blob", [1u8, 2u8, 3u8])?
    let secret = neotales.os.keyring.Secret.from_vec(neotales.os.keyring.get("com.myapp", "blob")?)
    let n = secret.len()
    assert secret.to_text() == .None
    secret.wipe()
    n
}
```

`Secret.from_vec` adopts the buffer from `get` without a second copy. `Secret.wipe()` overwrites the bytes you own; copies made by `clone` or by a backend are not reached. `Secret` equality compares byte by byte with early return and is not constant-time, so do not compare secrets with `==` for authentication decisions.

## List accounts without reading secrets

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

`list(.None)` and `list(.Some(""))` both mean list everything. `list_accounts(service_name)` returns just the account names. Neither returns secret bytes. Check `backend()` and `is_available()` when a deployment needs to know whether a usable store exists in this session.

## Identity and size rules to design around

- `service` and `account` must be 1 to 1024 bytes (`MAX_IDENTIFIER_BYTES`) with no ASCII control bytes (below `0x20`, or `0x7f`).
- `service` additionally may not contain `/` or `*`. On Windows the target name is `"${service}/${account}"`, so a slash in the service would let two identities collide, and `*` would act as a wildcard in a filtered list. Accounts may contain `/`.
- Secrets are capped at 2560 bytes (`MAX_SECRET_BYTES`), the Windows Credential Manager blob limit. Every layer enforces it before touching a backend. For larger blobs, use a native package directly.
- Errors never echo secret bytes, service names, or account names.

## Supported versus not yet supported

| Supported | Not supported |
| --- | --- |
| `(service, account)` set, get, delete, list on Windows, Linux, macOS, plus in-memory | Secrets over 2560 bytes through this unified layer |
| Text helpers `set_text` / `get_text` and byte helpers `set` / `get` | Storing a secret larger than the Windows limit portably |
| `Keyring.Auto`, pinned native layers, and `Keyring.Memory` | A native store on targets with none (for example Wasm): `Auto` reports `.Unsupported` and operations fail with `Unavailable` |
| Secret-free listing and redacted errors | Constant-time secret comparison |
