# neotales.ospm.archives recipes

All examples use namespace `neotales.ospm.archives` unless noted. Command builders return `neotales.exec.Command` and run nothing. `extract_archive_safe*` run the extraction and need `std.sys.Process` and `std.sys.Fs`.

## Build a GitHub release recipe

```blood
pub fn github_recipe() -> neotales.ospm.archives.GitHubReleaseRecipe fails { neotales.ospm.core.OspmError } {
    neotales.ospm.archives.GitHubReleaseRecipe.new(
        neotales.ospm.archives.GitHubRecipeSpec {
            owner: "cli", repo: "cli", tag: "v2.40.0", asset: "gh_2.40.0_linux_amd64.tar.gz"
        })?
}
```

The download URL has the shape `{download_base}/{owner}/{repo}/releases/download/{tag}/{asset}` and the API URL has the shape `{api_base}/repos/{owner}/{repo}/releases/tags/{tag}`. Bases default to the public GitHub endpoints; replace them with `with_api_base` / `with_download_base` (both validate the base and can fail):

```blood
let recipe = neotales.ospm.archives.GitHubReleaseRecipe.new(
    neotales.ospm.archives.GitHubRecipeSpec { owner: "o", repo: "r", tag: "v1", asset: "tool.zip" })?
let proxied = recipe.with_api_base("https://ghe.example.com/api/v3")?
let api = proxied.api_url()?
```

## Build a GitLab release recipe

```blood
let recipe = neotales.ospm.archives.GitLabReleaseRecipe.new(
    neotales.ospm.archives.GitLabRecipeSpec {
        project: "group/sub/tool", tag: "v1.0.0", asset: "tool-linux.tar.gz",
        asset_url: "https://gitlab.com/group/sub/tool/-/releases/v1.0.0/downloads/tool-linux.tar.gz"
    })?
let url = recipe.download_url()?
assert recipe.format() == .TarGz
```

`download_url` returns the validated `asset_url` you supplied. `api_url` percent-encodes the project path into one API segment. `with_api_base` replaces the default API base.

## Build an Aqua registry recipe

```blood
let template = "https://example.com/{{asset}}"
let recipe = neotales.ospm.archives.AquaRecipe.new("owner/tool", "1.0", template)?
let url = recipe.render_url("linux", "amd64", "tool.tar.gz")?
```

`render_url(os, arch, asset)` substitutes the template placeholders and validates the result as an HTTPS URL. `download_url` is an alias for `render_url`. `format(recipe, asset)` detects the format from the asset name.

## Build a raw HTTPS recipe with a pinned digest

```blood
let recipe = neotales.ospm.archives.HttpsArchiveRecipe.new(
    "https://example.com/tool.tar.gz",
    "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa")?
neotales.ospm.archives.verify_sha256(bytes, recipe.expected_sha256)?
```

The digest must be 64 hex characters (SHA-256) and is stored lowercase. `HttpsArchiveRecipe.verify_content(bytes)` checks the bytes against the pinned digest in one call.

## Detect a format by name or by magic bytes

```blood
assert neotales.ospm.archives.detect_archive_format("tool.tgz") == .TarGz
assert neotales.ospm.archives.detect_archive_format("tool.tar.xz") == .TarXz
assert neotales.ospm.archives.detect_archive_format("tool.tar.zst") == .TarZst
assert neotales.ospm.archives.detect_archive_format("tool.tar.bz2") == .TarBz2
assert neotales.ospm.archives.detect_archive_format("tool.tar") == .Tar
assert neotales.ospm.archives.detect_archive_format("tool.zip") == .Zip
assert neotales.ospm.archives.detect_archive_format("tool.gz") == .RawBinary
```

Suffixes are matched case-insensitively, and query strings and fragments are ignored: `detect_archive_format("https://example.com/tool.zip?dl=1")` is `.Zip`.

## Parse and verify a checksums file

```blood
let text = "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855  tool.tar.gz\n"
let digest = neotales.ospm.archives.parse_checksums_file(text, "tool.tar.gz")?
neotales.ospm.archives.verify_sha256_file(bytes, text, "tool.tar.gz")?
```

`parse_sha256_checksums_file` and `parse_sha512_checksums_file` are the hash-specific forms; `parse_checksums_file` is the generic one. The `verify_*_file` forms parse and compare in one call.

## Validate an archive entry path before extracting

```blood
assert neotales.ospm.archives.is_safe_archive_entry_path("bin/tool")
assert !neotales.ospm.archives.is_safe_archive_entry_path("../evil")
neotales.ospm.archives.validate_archive_entry_path("bin/tool")?
```

`validate_archive_entry_path` fails with `OspmError` on an unsafe path; `is_safe_archive_entry_path` is the boolean form.

## Download with explicit bounds

```blood
let options = neotales.ospm.archives.DownloadOptions.new()
let cmd = neotales.ospm.archives.download_command_with_options(
    "https://example.com/tool.tar.gz", "/tmp/tool.tar.gz", options)?
assert cmd.program() == "curl"
```

Defaults: `max_filesize` 536870912 bytes (512 MiB, passed to `curl --max-filesize`), `timeout_ms` 300000, `max_redirs` 10. A zero field selects the default. The builder restricts curl to HTTPS for the initial request and redirects (`--proto =https --proto-redir =https`).

## List archive entries

```blood
let cmd = neotales.ospm.archives.list_archive_entries_command("/tmp/tool.tar.gz", .TarGz)?
assert cmd.program() == "tar"
```

ZIP listing uses `unzip -Z -l`; TAR-family listing uses `tar` with the matching compression flag.

## Extract safely

```blood
pub fn extract_tool() -> () needs { std.sys.Process, std.sys.Fs } fails { neotales.ospm.core.OspmError } {
    neotales.ospm.archives.extract_archive_safe("/tmp/tool.tar.gz", "/tmp/tool-out", .TarGz)?
}
```

`extract_archive_safe_with_options(path, dest, format, options)` takes an `ExtractOptions`: `max_archive_bytes` 536870912, `max_file_bytes` 268435456, `max_total_bytes` 2147483648, `max_entries` 65536, `timeout_ms` 300000, plus strip-components (tar only; ZIP rejects a non-zero strip). Zero caps select the defaults. `extract_archive_command` and `extract_archive_command_with_options(path, dest, format, strip_components)` only build the argv.

## Hash raw bytes

```blood
let bytes: Vec<u8> = [104u8, 105u8]
let sha256 = neotales.ospm.archives.sha256_hex(bytes)
let sha512 = neotales.ospm.archives.sha512_hex(bytes)
neotales.ospm.archives.verify_sha512(bytes, sha512)?
```
