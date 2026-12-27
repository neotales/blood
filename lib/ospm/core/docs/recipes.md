# neotales.ospm.core recipes

Concrete patterns using only the exported API of this package. All functions below are in namespace `neotales.ospm.core` and take no system capabilities (`needs`) unless noted.

## Validate names and build a package reference

```blood
pub fn curl_reference() -> neotales.ospm.core.PackageRef fails { neotales.ospm.core.OspmError } {
    neotales.ospm.core.PackageRef.from_strs("curl", .Some("8.5.0"))?
}
```

Step by step, without the wrapper:

```blood
let name = neotales.ospm.core.PackageName.new("sysutils/ripgrep")?
let bare = neotales.ospm.core.PackageRef.new(name)
let pinned = bare.with_version_str("14.0")?
assert pinned.name.as_str() == "sysutils/ripgrep"
```

`PackageRef.with_version` takes an already validated `VersionSpec`; `with_version_str` parses the string for you and fails with `OspmError.InvalidVersion` on bad input.

## Check validity without constructing a value

```blood
assert neotales.ospm.core.PackageName.is_valid("@scope/pkg")
assert !neotales.ospm.core.PackageName.is_valid("")
assert !neotales.ospm.core.PackageName.is_valid("-rf")
assert neotales.ospm.core.VersionSpec.is_valid("v1.2.3")
assert !neotales.ospm.core.VersionSpec.is_valid("1.0 beta")
```

## Read a validated value back

```blood
let name = neotales.ospm.core.PackageName.new("owner/repo")?
assert name.value() == "owner/repo"
assert name.as_str() == "owner/repo"
let owned: str = name.into_string()
assert owned == "owner/repo"
```

`as_str_view` returns a zero-copy `view str` borrow of the same text. `into_string` consumes the wrapper.

## Choose safe defaults, then change one field

```blood
let opts = neotales.ospm.core.InstallOptions { allow_elevated: true }
assert opts.allow_elevated
assert opts.non_interactive
assert opts.timeout_ms == 0u64
```

`timeout_ms: 0u64` means the backend applies its own default timeout. `RemoveOptions` mirrors this shape and adds `purge: bool` (default `false`).

## Report installed and searched packages

```blood
let installed = neotales.ospm.core.InstalledPackage.new("curl", "8.5.0", "apt")
let found = neotales.ospm.core.SearchEntry.new("curl", "8.5.0", "transfer tool")
assert installed.name == "curl"
assert found.description == "transfer tool"
```

## Validate an HTTPS download URL

```blood
pub fn checked_url() -> str fails { neotales.ospm.core.OspmError } {
    neotales.ospm.core.validate_https_url("https://downloads.example.com/tool.tar.gz")?
}
```

`validate_https_url` fails with `OspmError.InvalidUrl` for malformed URLs and credentialed authorities, and with `OspmError.BlockedHost` for localhost names and non-global IP literals. It returns the URL unchanged on success.

## Sanitize backend stderr before logging it

```blood
let short = neotales.ospm.core.sanitize_stderr_default("warning: retrying\n")
assert short.len() > 0u64
```

`sanitize_stderr(raw, max_bytes)` caps the result at the byte limit you pass; `sanitize_stderr_default` uses `MAX_ERROR_STDERR_BYTES` (65536). Both strip terminal escape sequences and control characters from backend output.

## Report an error without leaking detail

```blood
let err = neotales.ospm.core.OspmError.command_failed("apt-get", 100, "some detail")
let text = neotales.ospm.core.OspmError.describe(err)
assert text.len() > 0u64
```

`OspmError.describe` and `OspmError.message` return one-line strings; `CommandFailed` program and detail are sanitized again inside `describe`.
