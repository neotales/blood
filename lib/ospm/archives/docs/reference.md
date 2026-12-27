# neotales.ospm.archives reference

Namespace `neotales.ospm.archives`, package version 0.0.3. Depends on `neotales.ospm.core` and `neotales.exec`.

## ArchiveFormat

| Variant | File names | `as_str` |
| --- | --- | --- |
| `Tar` | `.tar` | `tar` |
| `TarGz` | `.tar.gz`, `.tgz` | `tar.gz` |
| `TarXz` | `.tar.xz`, `.txz` | `tar.xz` |
| `TarBz2` | `.tar.bz2`, `.tbz2`, `.tbz` | `tar.bz2` |
| `TarZst` | `.tar.zst`, `.tzst` | `tar.zst` |
| `Zip` | `.zip` | `zip` |
| `RawBinary` | anything else | `raw` |

`ArchiveFormat.is_archive(format)` is false only for `RawBinary`. Detection by name is case-insensitive and ignores query strings and fragments. `detect_archive_format_from_magic(bytes)` returns `Option<ArchiveFormat>` from leading bytes.

External tools used by the command builders: `tar` for every TAR-family format (gzip, xz, bzip2, and zstd flags as appropriate) and `unzip` for ZIP listing and extraction. Extraction never overwrites existing files (`unzip -q -n`; tar is run with `--no-same-owner --no-same-permissions`).

## Recipes

| Recipe | Constructor | URL methods | Format method |
| --- | --- | --- | --- |
| `GitHubReleaseRecipe` | `new(spec: GitHubRecipeSpec)` with `owner`, `repo`, `tag`, `asset` | `api_url()`, `download_url()`, `with_api_base(base)`, `with_download_base(base)` | `format()` from asset name |
| `GitLabReleaseRecipe` | `new(spec: GitLabRecipeSpec)` with `project`, `tag`, `asset`, `asset_url` | `api_url()`, `download_url()` (the validated `asset_url`), `with_api_base(base)` | `format()` from asset name |
| `HttpsArchiveRecipe` | `new(url, expected_sha256)` | `download_url()` re-validates the URL | `format()` from URL path; `verify_content(bytes)` checks the pinned SHA-256 |
| `AquaRecipe` | `new(id, version, url_template)` | `render_url(os, arch, asset)`, `download_url(os, arch, asset)` (alias) | `format(asset)` from asset name |

All recipes validate on construction and again in `validate(recipe)` / the URL methods, so a hand-built struct literal cannot produce an unsafe URL. Every produced URL passes `neotales.ospm.core.validate_https_url`.

## Options and limits

| Constant | Value |
| --- | --- |
| `DEFAULT_ARCHIVE_SIZE_LIMIT` | 536870912 (512 MiB) |
| `DEFAULT_FILE_SIZE_LIMIT` | 268435456 (256 MiB) |
| `DEFAULT_TOTAL_SIZE_LIMIT` | 2147483648 (2 GiB) |
| `DEFAULT_MAX_ENTRIES` | 65536 |
| `DEFAULT_TIMEOUT_MS` | 300000 |
| `MAX_CHECKSUM_FILENAME_LEN` | 1024 |
| `MAX_TEMPLATE_BYTES` | 16384 |

`DownloadOptions.new()`: `max_filesize` 536870912, `timeout_ms` 300000, `max_redirs` 10. `ExtractOptions.new()`: the four size/entry caps above, `timeout_ms` 300000, and strip-components. Zero means default in both.

## Functions

- Checksums: `sha256_hex`, `sha512_hex`, `verify_sha256`, `verify_sha512`, `verify_sha256_file`, `verify_sha512_file`, `parse_checksums_file`, `parse_sha256_checksums_file`, `parse_sha512_checksums_file`.
- Paths: `is_safe_archive_entry_path`, `validate_archive_entry_path`.
- Commands: `download_command`, `download_command_with_options`, `extract_archive_command`, `extract_archive_command_with_options`, `list_archive_entries_command` (all return `neotales.exec.Command`, fail with `OspmError` on invalid input).
- Running extraction: `extract_archive_safe`, `extract_archive_safe_with_options` (need `std.sys.Process`, `std.sys.Fs`).

## Supported vs not yet supported

| Supported | Not yet supported |
| --- | --- |
| TAR, TAR.GZ, TAR.XZ, TAR.BZ2, TAR.ZST, ZIP detection by name and by magic bytes | 7z, RAR, and other formats: they detect as `RawBinary` |
| `curl` download limited to HTTPS, with size, time, and redirect caps | `http://` downloads: builders require HTTPS URLs |
| Safe extraction with entry-path checks and size/entry caps | Extraction of `RawBinary` via these helpers: install the single file as-is |
| SHA-256 and SHA-512 verification, inline or from a checksums file | MD5 or SHA-1 checksums |
| GitHub, GitLab, Aqua, and raw HTTPS recipes with re-validation | Non-HTTPS recipe bases: `checked_base` and `validate_https_url` reject them |
