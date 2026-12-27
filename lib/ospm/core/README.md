# neotales.ospm.core

Provide shared validation and security primitives for ospm backends.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/ospm/core --name neotales.ospm.core
```

No FFI; zero dependencies.

## What you can do

- 📦 Validate package names and versions.
- 🛡️ Sanitize command output and check non-global IP addresses.

## Examples

```blood
let scoped = neotales.ospm.core.PackageName.new("@scope/pkg")?
assert scoped.as_str() == "@scope/pkg"
assert !neotales.ospm.core.PackageName.is_valid("-force")
assert neotales.ospm.core.VersionSpec.is_valid(">=1.2,<2")
```

```blood
let clean = neotales.ospm.core.sanitize_stderr(
    "fetch https://user:secret@dl.example.org/a \u{1b}[31mfailed\u{1b}[0m", 1000u64)
// clean == "fetch https://[REDACTED]@dl.example.org/a failed"
```

Version specs preserve manager syntax. Windows backends must separately reject `.cmd` metacharacters before constructing command lines.

## Licence

Licensed under [MIT](../../../LICENSE.md).
