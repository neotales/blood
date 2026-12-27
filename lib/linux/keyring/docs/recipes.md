# neotales.linux.keyring recipes

Provide `neotales.linux.keyring.Sys` plus either `KernelKeyring.Live` (native) or `KernelKeyring.Memory` (tests) at an authorized root. On macOS and Windows the shim reports `KeyringError.Unsupported` for every operation except `is_available`. This kernel keyring is distinct from the D-Bus Secret Service in `neotales.linux.libsecret`.

## Store a key and read it back

Use `.Process` unless you need a session or user keyring. `.Thread` is thread-local, and a Blood task may migrate between worker threads, so prefer `.Process` by default.

```blood
provide { neotales.linux.keyring.Sys, neotales.linux.keyring.KernelKeyring.Live } {
    let id = neotales.linux.keyring.add_key("user", "myapp/api-key", std.bytes.of_str("value"), .Process)?
    let payload = neotales.linux.keyring.read_key(id)?
}
```

## Request a key by type and description

`request_key` links the found key into the destination keyring and returns its serial. It fails with `NotFound` when no such key exists; there is no callout upcall.

```blood
pub fn fetch() -> i32 needs { neotales.linux.keyring.KernelKeyring } fails { neotales.linux.keyring.KeyringError } {
    neotales.linux.keyring.request_key("user", "myapp/api-key", .Process)?
}
```

## Update a payload and set an expiry

`update_key` replaces the payload of an existing serial. `set_timeout` with `seconds == 0` clears the timeout.

```blood
pub fn rotate(id: i32) -> () needs { neotales.linux.keyring.KernelKeyring } fails { neotales.linux.keyring.KeyringError } {
    neotales.linux.keyring.update_key(id, std.bytes.of_str("new-value"))?
    neotales.linux.keyring.set_timeout(id, 3600u32)?
}
```

## Describe a key without reading its payload

`KeyDescription` carries the key type, owning uid and gid, permission bitmask, and full description. The description may itself contain semicolons.

```blood
pub fn owner_of(id: i32) -> u32 needs { neotales.linux.keyring.KernelKeyring } fails { neotales.linux.keyring.KeyringError } {
    neotales.linux.keyring.describe_key(id)?.uid
}
```

## Revoke, invalidate, and unlink

Revoking makes the payload permanently unreadable. Invalidating schedules the key for garbage collection, so later reads fail instead of returning the payload. Unlinking removes one link from a keyring.

```blood
pub fn retire(id: i32) -> () needs { neotales.linux.keyring.KernelKeyring } fails { neotales.linux.keyring.KeyringError } {
    neotales.linux.keyring.revoke_key(id)?
    neotales.linux.keyring.unlink_key(id, .Process)?
    neotales.linux.keyring.invalidate_key(id)?
}
```

## List and search a keyring

`list_keyring` returns serials linked directly in the keyring. An absent keyring lists as empty.

```blood
pub fn ids() -> Vec<i32> needs { neotales.linux.keyring.KernelKeyring } fails { neotales.linux.keyring.KeyringError } {
    neotales.linux.keyring.list_keyring(.Session)?
}
```
