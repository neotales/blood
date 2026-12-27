# neotales.keepass

Reads and writes KeePass KDBX databases, including entries, groups, key files, and one-time-password settings.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/keepass --name neotales.keepass
```

Blood and its crypto are pre-alpha and unaudited. Do not use this package to protect production credentials.

## What you can do

**Open a database and look up an entry.** 🔑 Use a password credential and a group/title path.

```blood
let credentials = neotales.keepass.Credentials.from_password("database-password")?
let database = neotales.keepass.KeePassDb.open_file("/path/to/vault.kdbx", credentials)?
let entry = neotales.keepass.get_entry_by_path(database, "Apps/Example")?
```

**Create groups and entries, then save.** 🗄️ `create_group` is idempotent and `set_entry` inserts or replaces at a path. Saving needs `std.sys.Random`.

```blood
test "build a database" {
    provide { std.sys.Random.Fixed } {
        let db: neotales.keepass.KeePassDb = neotales.keepass.KeePassDb.new()
        neotales.keepass.create_group(mut db, "Finance/Banks")?
        let mut checking = neotales.keepass.Entry.with_title("Checking")
        neotales.keepass.Entry.set_username(mut checking, "alice")
        neotales.keepass.Entry.set_password(mut checking, "s3cr3t")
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

**Search, snapshot history, and merge.** 🔍 Search skips protected values unless you ask otherwise, history keeps capped snapshots per entry, and `merge_from` prefers newer entries by UUID.

```blood
let hits: Vec<neotales.keepass.Entry> = neotales.keepass.search_entries(db, "alice")
assert !hits.is_empty()
let changed: bool = neotales.keepass.KeePassDb.merge_from(mut db, other)
```

**Combine a password with a key file or challenge-response.** 🛡️ Components join the composite key, so the wrong component opens nothing. The 32-byte challenge response comes from your hardware token.

```blood
let mut creds = neotales.keepass.Credentials.from_password("database-password")?
neotales.keepass.Credentials.set_challenge_response(mut creds, response32)?
assert neotales.keepass.Credentials.has_challenge_response(creds)
```

**Generate a TOTP code.** ⏱️ Parse an `otpauth://` URI, then generate a code for a Unix timestamp. KeePassXC `otp` fields and KeePass 2.x `TimeOtp-*` / `HmacOtp-*` fields are understood through `Entry.otp_uri`.

```blood
let uri = neotales.keepass.parse_otp_uri("otpauth://totp/Issuer:alice?secret=GEZDGNBVGY3TQOJQGEZDGNBVGY3TQOJQ&issuer=Issuer&digits=6")?
let code = neotales.keepass.OtpUri.generate_code(uri, 1_700_000_000u64)?
```

**Read the deep-dive docs.** 📚 [Format and capabilities](docs/format-and-capabilities.md) covers KDBX 3.1, 4.0, and 4.1, the KDFs and ciphers, and what is not yet supported. [Recipes](docs/recipes.md) has pasteable snippets for opening, creating, editing, searching, history, merge, OTPs, and challenge-response.

## Licence

[MIT](../../LICENSE.md)
