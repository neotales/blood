# neotales.keepass

Reads and writes KeePass KDBX databases, including entries, groups, key files, and one-time-password settings.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/keepass --name neotales.keepass
```

Blood and its crypto are pre-alpha and unaudited. Do not use this package to protect production credentials.

## What you can do 🔑

**Open a database and look up an entry.** Use a password credential and a group/title path.

```blood
let credentials = neotales.keepass.Credentials.from_password("database-password")?
let database = neotales.keepass.KeePassDb.open_file("/path/to/vault.kdbx", credentials)?
let entry = neotales.keepass.get_entry_by_path(database, "Apps/Example")?
```

**Generate a TOTP code.** Parse an `otpauth://` URI, then generate a code for a Unix timestamp.

```blood
let uri = neotales.keepass.parse_otp_uri("otpauth://totp/Issuer:alice?secret=GEZDGNBVGY3TQOJQGEZDGNBVGY3TQOJQ&issuer=Issuer&digits=6")?
let code = neotales.keepass.OtpUri.generate_code(uri, 1_700_000_000u64)?
```

## Licence

[MIT](../../LICENSE.md)
