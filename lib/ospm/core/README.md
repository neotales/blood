# neotales.ospm.core

Shared validated types, errors, and URL and stderr safety checks for the OSPM package-manager backends.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/ospm/core --name neotales.ospm.core
```

This package has no dependencies of its own. It defines the types the other OSPM packages pass around: `PackageName`, `VersionSpec`, `PackageRef`, `InstalledPackage`, `SearchEntry`, `InstallOptions`, `RemoveOptions`, `ManagerKind`, and `OspmError`.

## What you can do

**Validate a package name once.** 📦 `PackageName.new` rejects empty names, names over 256 bytes (`MAX_PACKAGE_NAME_LEN`), names starting with `-`, whitespace and control characters, and shell metacharacters. Scoped names such as `@scope/pkg` and path-like names such as `sysutils/ripgrep` are accepted.

```blood
let scoped = neotales.ospm.core.PackageName.new("@scope/pkg")?
assert scoped.as_str() == "@scope/pkg"
assert !neotales.ospm.core.PackageName.is_valid("-force")
assert neotales.ospm.core.PackageName.is_valid("libc6:amd64")
```

**Pin a version spec.** 🔒 `VersionSpec.new` rejects empty specs, specs over 128 bytes (`MAX_VERSION_SPEC_LEN`), and specs starting with `-` or containing whitespace or control characters. Manager syntax such as ranges is kept verbatim for the backend.

```blood
assert neotales.ospm.core.VersionSpec.is_valid(">=1.2,<2")
let reference = neotales.ospm.core.PackageRef.from_strs("curl", .Some("8.5.0"))?
assert reference.name.as_str() == "curl"
```

**Build install and remove options.** The defaults refuse elevation and prompts: `allow_elevated: false`, `non_interactive: true`, `force: false`, `global: false`, `timeout_ms: 0u64` (the backend default). Set only the fields you need.

```blood
let install = neotales.ospm.core.InstallOptions.new()
let remove = neotales.ospm.core.RemoveOptions.new()
assert install.non_interactive
assert !remove.purge
```

**Check a download URL before fetching it.** 🛡️ `validate_https_url` requires a well-formed `https://` URL with no userinfo credentials and rejects blocked hosts with `OspmError.BlockedHost`. URLs are capped at `MAX_HTTPS_URL_LEN` (8192) bytes.

```blood
let url = neotales.ospm.core.validate_https_url("https://example.com/tool.tar.gz")?
assert url == "https://example.com/tool.tar.gz"
assert neotales.ospm.core.is_blocked_hostname("localhost")
```

See the [recipes](docs/recipes.md) for validation, option, and error-reporting patterns, and the [reference](docs/reference.md) for the full type and function list.

## Licence

[MIT](../../../LICENSE.md)
