# neotales.ssh

Implements SSH-2 wire encoding, authentication, session channels, SFTP, and TCP client support in Blood.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/ssh --name neotales.ssh
```

## What you can do

**Encode and read SSH wire values.** The reader rejects malformed encodings. 🔒

```blood
let mut writer = neotales.ssh.WireWriter.new()
writer.write_u8(42u8)
writer.write_string(b"hello")?
let bytes = writer.into_vec()
let mut reader = neotales.ssh.WireReader.new(bytes)
assert reader.read_u8()? == 42u8
assert reader.read_string()? == b"hello".to_vec()
```

Blood and its crypto are pre-alpha and unaudited. Do not use this package in production or for secrets exposed to timing observers.

## Licence

[MIT](../../LICENSE.md)
