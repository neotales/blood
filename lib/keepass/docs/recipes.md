# Recipes

Pasteable Blood 0.0.25 snippets for `neotales.keepass`. Blood and its crypto are pre-alpha and unaudited; do not use this package to protect production credentials. Saving needs `std.sys.Random`; the snippets use `std.sys.Random.Fixed` inside `provide` blocks for determinism, and applications should provide `std.sys.Random.Live` instead. File functions need `std.sys.Fs`.

## Open a database and look up an entry

```blood
let credentials = neotales.keepass.Credentials.from_password("database-password")?
let database = neotales.keepass.KeePassDb.open_file("/path/to/vault.kdbx", credentials)?
let entry = neotales.keepass.get_entry_by_path(database, "Apps/Example")?
```

Paths are `Group/Title` strings and match case-insensitively. `get_entry_by_path` fails when the entry is absent; `find_entry_by_path` returns `Option<Entry>` instead.

## Credentials: password, key file, and challenge-response

```blood
let creds = neotales.keepass.Credentials.from_password("correct horse battery staple")?
let bytes: Vec<u8> = neotales.keepass.KeePassDb.save_bytes(db, creds)?
```

```blood
let keyfile = neotales.keepass.KeyFile.parse(keyfile_bytes)?
let creds = neotales.keepass.Credentials.from_password_and_keyfile("hunter2", keyfile)?
let bytes: Vec<u8> = neotales.keepass.KeePassDb.save_bytes_with_options(
    db, creds, neotales.keepass.WriteOptions.for_tests())?
```

```blood
let mut creds = neotales.keepass.Credentials.from_password("database-password")?
neotales.keepass.Credentials.set_challenge_response(mut creds, response32)?
assert neotales.keepass.Credentials.has_challenge_response(creds)
let bytes: Vec<u8> = neotales.keepass.KeePassDb.save_bytes(db, creds)?
neotales.keepass.Credentials.wipe(mut creds)
```

The challenge response must be exactly 32 bytes. It joins the composite key, so a wrong response opens nothing, exactly like a wrong password. Obtain the response from your hardware token; this package does not perform the exchange.

## Create a database with groups and entries

```blood
test "build a database" {
    provide { std.sys.Random.Fixed } {
        let db: neotales.keepass.KeePassDb = neotales.keepass.KeePassDb.new()
        neotales.keepass.create_group(mut db, "Finance/Banks")?
        let mut checking = neotales.keepass.Entry.with_title("Checking")
        neotales.keepass.Entry.set_username(mut checking, "alice")
        neotales.keepass.Entry.set_password(mut checking, "s3cr3t")
        neotales.keepass.Entry.set_url(mut checking, "https://example.com/Checking")
        neotales.keepass.Entry.set_notes(mut checking, "note for Checking")
        neotales.keepass.set_entry(mut db, "Finance/Banks/Checking", checking)?
        let creds = neotales.keepass.Credentials.from_password("database-password")?
        let bytes: Vec<u8> = neotales.keepass.KeePassDb.save_bytes_with_options(
            db, creds, neotales.keepass.WriteOptions.for_tests())?
        let reopened: neotales.keepass.KeePassDb = neotales.keepass.KeePassDb.open_bytes(bytes, creds)?
        assert neotales.keepass.Entry.password(
            neotales.keepass.get_entry_by_path(reopened, "Finance/Banks/Checking")?) == "s3cr3t"
    }
}
```

`create_group` creates parent groups as needed and is idempotent. `set_entry` inserts or replaces the entry at the path. `WriteOptions.for_tests()` uses cheap KDF parameters for round-trip tests; use `WriteOptions.default()` for real vaults.

## Save to a file and reopen it

```blood
test "file round trip" {
    provide { std.sys.Random.Fixed } {
        let creds = neotales.keepass.Credentials.from_password("file-pw")?
        let db: neotales.keepass.KeePassDb = neotales.keepass.KeePassDb.new()
        neotales.keepass.KeePassDb.save_file_with_options(
            db, "/tmp/vault.kdbx", creds, neotales.keepass.WriteOptions.for_tests())?
        let reopened: neotales.keepass.KeePassDb = neotales.keepass.KeePassDb.open_file("/tmp/vault.kdbx", creds)?
        assert neotales.keepass.KeePassDb.describe(reopened).len() > 0u64
    }
}
```

`open_file` needs `std.sys.Fs`; `save_file` needs `std.sys.Random` and `std.sys.Fs`. In an application, wrap the whole block in `provide { std.sys.Random.Live, std.sys.Fs } { ... }` at the root; the test blocks above rely on the test harness layers.

## Edit entries in place

```blood
let mut entry = neotales.keepass.get_entry_by_path(db, "Finance/Banks/Checking")?
neotales.keepass.Entry.set_password(mut entry, "new-password")
neotales.keepass.Entry.set_field(mut entry, "PIN", "1234", true)
neotales.keepass.Entry.set_field(mut entry, "Public note", "visible", false)
neotales.keepass.set_entry(mut db, "Finance/Banks/Checking", entry)?
let pin = neotales.keepass.Entry.field_value(entry, "PIN")
```

`set_field(key, value, protected)` marks the value for inner-stream protection when `protected` is true. Read values back with `field_value` (empty string when absent), `get_field` (optional `Field`), `password`, `username`, `url`, and `notes`.

## Search entries

```blood
let hits: Vec<neotales.keepass.Entry> = neotales.keepass.search_entries(db, "alice")
assert !hits.is_empty()
assert neotales.keepass.search_entries(db, "no-such-text-anywhere").is_empty()
assert neotales.keepass.search_entries_including_protected(db, "s3cr3t-checked").len() > 0u64
```

`search_entries` does not match protected values. Use `search_entries_including_protected` only when protected values must be searchable. The methods `KeePassDb.search_entries(db, query)` and `KeePassDb.search_entries_including_protected(db, query)` are the same operations.

## History snapshots

```blood
let mut checking = neotales.keepass.Entry.with_title("Checking")
neotales.keepass.Entry.set_password(mut checking, "pw-v1")
let snap1 = checking.clone()
neotales.keepass.Entry.set_password(mut checking, "pw-v2")
let snap2 = checking.clone()
neotales.keepass.Entry.push_history(mut checking, snap1.clone(), 2i32, -1i64)
neotales.keepass.Entry.push_history(mut checking, snap2, 2i32, -1i64)
assert checking.history.len() == 2u64
```

`push_history` on an entry keeps at most `max_items` snapshots and `max_size` bytes (`-1` disables the size cap in the tests above). The database-level helpers `KeePassDb.push_history(mut db, path, snapshot)` and `KeePassDb.prune_history(mut db, path)` find the entry by path and report whether they did anything.

## Merge another database

```blood
let changed: bool = neotales.keepass.KeePassDb.merge_from(mut db, other)
if changed {
    let bytes: Vec<u8> = neotales.keepass.KeePassDb.save_bytes(db, creds)?
}
```

`merge_from` merges entries by UUID, preferring newer copies, and returns `false` when nothing changed (for example merging a database into itself).

## One-time passwords from an otpauth URI

```blood
let uri = neotales.keepass.parse_otp_uri("otpauth://totp/Issuer:alice?secret=GEZDGNBVGY3TQOJQGEZDGNBVGY3TQOJQ&issuer=Issuer&digits=6")?
let code = neotales.keepass.OtpUri.generate_code(uri, 1_700_000_000u64)?
```

HOTP URIs use their `counter` parameter instead of the timestamp:

```blood
let hotp_uri = neotales.keepass.parse_otp_uri("otpauth://hotp/bob?secret=GEZDGNBVGY3TQOJQGEZDGNBVGY3TQOJQ&counter=7")?
assert neotales.keepass.OtpUri.generate_code(hotp_uri, 0u64)? == "162583"
```

Direct computation without a URI:

```blood
let secret: Vec<u8> = std.bytes.of_str("12345678901234567890")
assert neotales.keepass.hotp(secret.clone(), 0u64, 6u32, .Sha1)? == "755224"
assert neotales.keepass.totp(secret.clone(), 59u64, 30u64, 8u32, .Sha1)? == "94287082"
assert neotales.keepass.verify_totp(secret.clone(), "94287082", 59u64, 30u64, 8u32, .Sha1, 1u64)?
```

Note the package-level `totp` returns the code string, while `neotales.crypto.totp_at` returns a `TotpCode`. Both delegate to the same RFC 6238 computation.

## One-time passwords from entry fields

KeePassXC entries carry an `otp` field with an `otpauth://` URI. KeePass 2.x entries carry `TimeOtp-*` fields (time-based) or `HmacOtp-*` fields (counter-based). `Entry.otp_uri` understands all three forms:

```blood
let mut entry = neotales.keepass.Entry.with_title("TOTP entry")
entry.fields.push(neotales.keepass.Field.protected_field("otp", "otpauth://totp/Issuer:alice?secret=GEZDGNBVGY3TQOJQGEZDGNBVGY3TQOJQ&issuer=Issuer"))
match neotales.keepass.Entry.otp_uri(entry) {
    .Some(uri) => assert neotales.keepass.OtpUri.generate_code(uri, 59u64)?.len() == 6u64,
    .None => assert false,
}
```

```blood
let mut timed = neotales.keepass.Entry.with_title("TimeOtp entry")
timed.fields.push(neotales.keepass.Field.plain("TimeOtp-Secret-Base32", "GEZDGNBVGY3TQOJQGEZDGNBVGY3TQOJQ"))
timed.fields.push(neotales.keepass.Field.plain("TimeOtp-Period", "30"))
timed.fields.push(neotales.keepass.Field.plain("TimeOtp-Length", "6"))
timed.fields.push(neotales.keepass.Field.plain("TimeOtp-Algorithm", "SHA1"))
assert neotales.keepass.Entry.totp_code_at(timed, 59u64) == .Some(neotales.keepass.Entry.try_otp_code_at(timed, 59u64)?)
```

```blood
let mut counted = neotales.keepass.Entry.with_title("HmacOtp entry")
counted.fields.push(neotales.keepass.Field.plain("HmacOtp-Secret-Base32", "GEZDGNBVGY3TQOJQGEZDGNBVGY3TQOJQ"))
counted.fields.push(neotales.keepass.Field.plain("HmacOtp-Counter", "0"))
counted.fields.push(neotales.keepass.Field.plain("HmacOtp-Length", "6"))
let uri = neotales.keepass.Entry.otp_uri(counted)?
assert neotales.keepass.OtpUri.generate_code(uri, 0u64)? == "162583"
```

`Entry.otp_code_at` returns `Option<str>`; `Entry.try_otp_code_at` fails with `KeepassError` when the entry has no OTP configuration. Algorithm spellings `SHA1`, `HMAC-SHA-256`, and `hmac-sha-512` are accepted for `TimeOtp-Algorithm`, with case and surrounding whitespace tolerated.

## Choose write options

`WriteOptions.default()` writes KDBX 4.0 with AES-256-CBC, Argon2id, ChaCha20 inner stream, and gzip. Adjust fields directly for other combinations, or save KDBX 3 output:

```blood
let opts = neotales.keepass.WriteOptions.default()
let bytes: Vec<u8> = neotales.keepass.KeePassDb.save_bytes_with_options(db, creds, opts)?
let legacy: Vec<u8> = neotales.keepass.KeePassDb.save_kdbx3_bytes_with_options(db, creds, opts)?
```

Inner stream `.None` is rejected on save: a vault whose protected values are merely base64 is never written. Set `opts.version` to `neotales.keepass.VERSION_41` to write KDBX 4.1; other version values fall back to 4.0.

## Open untrusted files with limits

```blood
let limits = neotales.keepass.Limits.strict()
let db: neotales.keepass.KeePassDb = neotales.keepass.KeePassDb.open_bytes_with_limits(bytes, creds, limits)?
```

`Limits.strict()` tightens the size, block, KDF, and XML caps applied while parsing. A wrong password against a saved vault fails on open; tampered headers, tampered bodies, and wrong key files also fail rather than returning a partial database.
