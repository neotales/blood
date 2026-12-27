# neotales.ospm.archives

Validates checksums and archive paths, then builds safe download and extraction operations.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/ospm/archives --name neotales.ospm.archives
```

## What you can do

**Verify bytes against a digest.** Use the expected digest from a trusted release source. ✨

```blood
let digest = neotales.ospm.archives.sha256_hex(bytes)
neotales.ospm.archives.verify_sha256(bytes, digest)?
```

Extraction and download command helpers start external programs and write files. Recipe URL validation requires HTTPS.

## Licence

[MIT](../../../LICENSE.md)
