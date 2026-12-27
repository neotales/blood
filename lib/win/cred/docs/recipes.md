# neotales.win.cred recipes

Provide `neotales.win.cred.Sys` plus either `WinCredStore.Live` (native Credential Manager) or `WinCredStore.Memory` (tests and headless sessions where the real vault may be locked) at an authorized root. On Linux and macOS every live operation except `is_available` fails with `CredError.UnsupportedPlatform`.

## Store and read a text secret

The free helpers default to the generic type. `get_text` returns `None` when the stored bytes are not valid UTF-8 and wipes its intermediate copy.

```blood
pub fn round_trip() -> Option<str> needs { neotales.win.cred.WinCredStore } fails { neotales.win.cred.CredError } {
    neotales.win.cred.set_text("git:https://host", "alice", "token")?
    neotales.win.cred.get_text("git:https://host")?
}
```

## Read a typed credential and wipe it

`get` returns a `Credential`; `secret_text()` decodes the secret or returns `None`, and `wipe()` zeroes the held copy. `meta(cred)` projects secret-free metadata.

```blood
pub fn read_and_wipe() -> Option<str> needs { neotales.win.cred.WinCredStore } fails { neotales.win.cred.CredError } {
    let cred = neotales.win.cred.get("myapp/api-key")?
    let text = cred.secret_text()
    cred.wipe()
    text
}
```

## Write a non-generic credential

Set `cred_type` and `persist` on a `Credential` built by hand, then `write` it. Targets match ASCII case-insensitively. Writes enforce `MAX_SECRET_BYTES`.

```blood
pub fn put_domain() -> () needs { neotales.win.cred.Sys } fails { neotales.win.cred.CredError } {
    let cred = neotales.win.cred.Credential {
        target_name: "svc/host",
        user_name: "u1",
        comment: "",
        secret: std.bytes.of_str("domain-secret"),
        cred_type: .DomainPassword,
        persist: .LocalMachine,
    }
    neotales.win.cred.write(cred)?
}
```

## Enumerate with a prefix filter

Use a literal prefix plus a trailing `*` (such as `myapp/*`) so the filter behaves the same on `Live` and `Memory`. The memory layer additionally honors full-glob `*` patterns; `Live` does not, so portable code must use trailing-`*` filters only.

```blood
pub fn list_prefix() -> Vec<neotales.win.cred.CredentialMeta> needs { neotales.win.cred.WinCredStore } fails { neotales.win.cred.CredError } {
    neotales.win.cred.list(.Some("myapp/*"))?
}
```

## Remove a credential

`remove(target)` deletes the generic credential and fails with `NotFound` when none exists.

```blood
pub fn forget() -> () needs { neotales.win.cred.WinCredStore } fails { neotales.win.cred.CredError } {
    neotales.win.cred.remove("myapp/api-key")?
}
```

## Use the native surface directly

The free functions over `Sys` are `read(target, cred_type)`, `write(cred)`, `delete(target, cred_type)`, `enumerate(filter)`, and `is_available()`. Prefer the service helpers so one call site works over either layer.

```blood
pub fn native() -> bool needs { neotales.win.cred.Sys } {
    neotales.win.cred.is_available()
}
```
