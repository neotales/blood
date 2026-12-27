# neotales.darwin.keychain recipes

Provide `neotales.darwin.keychain.Sys` plus either `KeychainStore.Live` (native) or `KeychainStore.Memory` (tests and development only; secrets live in plain memory) at an authorized root. On Linux and Windows the stub fails every operation except `is_available` with `KeychainError.UnsupportedPlatform`.

## Store and read a text secret

Use the free helpers for the generic-password class. `set` upserts: writing an existing identity replaces the label and secret.

```blood
provide { neotales.darwin.keychain.Sys, neotales.darwin.keychain.KeychainStore.Live } {
    neotales.darwin.keychain.set_text("com.myapp.api-key", "alice", "secret")?
    let text = neotales.darwin.keychain.get_text("com.myapp.api-key", "alice")?
}
```

## Store and read binary secrets

`set` takes `Vec<u8>`; `get` returns a `KeychainItem` whose `secret` field holds the bytes. Call `wipe` to zero a held copy when you no longer need it.

```blood
pub fn put_blob() -> () needs { neotales.darwin.keychain.KeychainStore } fails { neotales.darwin.keychain.KeychainError } {
    neotales.darwin.keychain.set("blob/demo", "one", "blob label", [255u8, 0u8, 1u8])?
    let item = neotales.darwin.keychain.get("blob/demo", "one")?
    let bytes = item.secret.clone()
    item.wipe()
}
```

## Build items with the constructors

`KeychainItem.generic`, `generic_text`, `internet`, and `internet_text` build items, and `meta(item)` projects secret-free metadata. Pass the item to the service `set` when you need a non-generic class.

```blood
pub fn build() -> neotales.darwin.keychain.KeychainItem {
    neotales.darwin.keychain.KeychainItem.generic_text("com.myapp.api-key", "alice", "secret")
}
```

## Write through the service with an item class

The service methods take an `ItemClass`. Generic password is the default; internet password is keyed by server and account.

```blood
pub fn via_service() -> () needs { neotales.darwin.keychain.KeychainStore } fails { neotales.darwin.keychain.KeychainError } {
    let item = neotales.darwin.keychain.KeychainItem.internet("svc.example", "alice", "label", std.bytes.of_str("s3cr3t"))
    neotales.darwin.keychain.KeychainStore.set(item)?
    let back = neotales.darwin.keychain.KeychainStore.get("svc.example", "alice", .InternetPassword)?
}
```

## List and delete items

`list(service_filter)` lists generic items, optionally restricted to one exact service. `delete` fails with `NotFound` when no item matches.

```blood
pub fn sweep() -> Vec<neotales.darwin.keychain.KeychainItemMeta> needs { neotales.darwin.keychain.KeychainStore } fails { neotales.darwin.keychain.KeychainError } {
    let all = neotales.darwin.keychain.list(.None)?
    neotales.darwin.keychain.delete("com.myapp.api-key", "alice")?
    all
}
```

## Check availability before calling

`KeychainStore.is_available()` is always `true` on `Memory` and reports the native probe on `Live`.

```blood
pub fn ready() -> bool needs { neotales.darwin.keychain.KeychainStore } {
    neotales.darwin.keychain.KeychainStore.is_available()
}
```
