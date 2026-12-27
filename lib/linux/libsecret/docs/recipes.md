# neotales.linux.libsecret recipes

Provide `neotales.linux.libsecret.Sys` plus either `SecretStore.Live` (native) or `SecretStore.Memory` (tests) at an authorized root. Linux needs `libsecret-1.so.0` and a Secret Service daemon answering on the session bus; macOS and Windows link a stub and fail with `SecretError.UnsupportedPlatform`.

## Store and read a text secret

The free helpers use the generic schema with `service` and `username` attributes, in the `default` collection, labelled `service/account`.

```blood
provide { neotales.linux.libsecret.Sys, neotales.linux.libsecret.SecretStore.Live } {
    neotales.linux.libsecret.set_text("myapp/api-key", "alice", "secret")?
    let value = neotales.linux.libsecret.get_text("myapp/api-key", "alice")?
}
```

## Store a binary secret

Use `set` with a `Vec<u8>` when the secret is not text. `get` returns the raw bytes and fails with `NotFound` when none exist.

```blood
pub fn put_blob() -> () needs { neotales.linux.libsecret.SecretStore } fails { neotales.linux.libsecret.SecretError } {
    neotales.linux.libsecret.set("blob/demo", "one", [255u8, 0u8, 1u8])?
    let bytes = neotales.linux.libsecret.get("blob/demo", "one")?
}
```

## Delete a secret by service and account

`delete` clears the matching item and fails with `NotFound` when nothing matched, even though the underlying `clear` reports absence as `false`.

```blood
pub fn forget() -> () needs { neotales.linux.libsecret.SecretStore } fails { neotales.linux.libsecret.SecretError } {
    neotales.linux.libsecret.delete("myapp/api-key", "alice")?
}
```

## Use a custom schema and attributes

Call the service methods directly with a `Schema` and `Attribute` list when the generic schema does not fit. `Schema.generic(name)` and `Schema.new(name, attribute_names)` build schemas; `Attribute.new(key, value)` builds one attribute.

```blood
pub fn custom() -> () needs { neotales.linux.libsecret.Sys } fails { neotales.linux.libsecret.SecretError } {
    let schema = neotales.linux.libsecret.Schema.generic("org.example.MyApp")
    let attrs = [neotales.linux.libsecret.Attribute.new("service", "myapp"), neotales.linux.libsecret.Attribute.new("username", "alice")]
    neotales.linux.libsecret.store("default", schema, "myapp/alice", attrs, std.bytes.of_str("s3cr3t"))?
    let bytes = neotales.linux.libsecret.lookup(schema, attrs)?
}
```

## Search metadata and clear matches

`search` lists secret-free metadata for items matching the schema and every given attribute. An empty attribute list matches every item under the schema. `clear` deletes every match and returns whether anything was removed.

```blood
pub fn sweep(schema: neotales.linux.libsecret.Schema) -> bool needs { neotales.linux.libsecret.Sys } fails { neotales.linux.libsecret.SecretError } {
    let metas = neotales.linux.libsecret.search(schema, [])?
    neotales.linux.libsecret.clear(schema, [])?
}
```

## Wipe a held secret item

`SecretItem` carries the secret bytes. Call `wipe` to zero them, and `secret_text` to decode as text or get `None` for non-UTF-8 bytes.

```blood
pub fn drop_secret(mut item: neotales.linux.libsecret.SecretItem) -> Option<str> {
    let text = item.secret_text()
    item.wipe()
    text
}
```
