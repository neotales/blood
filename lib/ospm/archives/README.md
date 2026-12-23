# neotales.ospm.archives (Blood)

Strict checksum-file parsing and verification, archive format
detection, archive member path-traversal validation, and validated
release download recipes (GitHub, GitLab, direct HTTPS, and
Aqua-style URL templates). A Blood port of the verified-download
surface of
[`rs-ospm`'s archives crate](https://github.com/neotales/rs-ospm/tree/dev/archives),
built on `neotales.ospm.core` (`OspmError`, `validate_https_url`)
and Blood `std.crypto` SHA-256/SHA-512. Everything here is pure
in-memory resolution and verification: no network is touched, and
every download URL a recipe can produce is funnelled through
`validate_https_url` — HTTPS only, no embedded credentials, and no
localhost/`.local`/`.internal` or non-global-IP hosts.

## Install

This package lives at `lib/ospm/archives` in the `neotales/blood`
workspace:

```sh
blood pkg add github:neotales/blood@v0.1.0 --path lib/ospm/archives
```

Examples below are from a consuming package, so names carry the
`neotales.ospm.archives.` prefix.

## Examples

**Verify bytes against a digest.** Expectations must be exactly
64 (SHA-256) or 128 (SHA-512) hex characters; malformed expectations
fail `ParseError`, mismatches fail `ChecksumMismatch`, and the
comparison decodes the expectation and compares in constant time
(`std.crypto.ct_eq`).

```blood
let digest = neotales.ospm.archives.sha256_hex(b"hello")
// digest == "2cf24dba5fb0a30e26e83b2ac5b9e29e1b161e5c1fa7425e73043362938b9824"

pub fn check_hello() -> bool {
    match (try neotales.ospm.archives.verify_sha256(b"hello", digest)) {
        .Ok(()) => true,
        .Err(_) => false,
    }
}
```

**Parse a `SHA256SUMS.txt` strictly.** The whole file must parse —
coreutils shape `<hex><space>[<space>|*]<filename>` per line —
before the entry for your file is returned (lowercased). Conflicting
duplicates for the same name are rejected; identical duplicates are
tolerated; a missing entry is `NotFound`. GNU escaped lines (leading
`\`) are rejected rather than guessed at.

```blood
let sums = "2cf24dba…9824  tool.tar.gz\ne3b0c442…2b855  other.zip\n"
let want = neotales.ospm.archives.parse_sha256_checksums_file(sums, "tool.tar.gz")?
// want == the SHA-256 above, lowercased

pub fn verify_download(bytes: [u8], sums: str) -> () fails { neotales.ospm.core.OspmError } {
    neotales.ospm.archives.verify_sha256_file(bytes, sums, "tool.tar.gz")?
}
```

**Detect formats and vet member paths.** Format detection is by
suffix (`.tar.gz`/`.tgz`, `.tar.xz`/`.txz`, `.tar.zst`/`.tzst`,
`.zip`, else `RawBinary`), with a magic-bytes cross-check for
downloaded content. Member paths reject absolute paths, Windows
drive prefixes, UNC roots, `..` segments on either separator, NUL
and other controls, and empty interior segments — before extraction,
not during it.

```blood
assert neotales.ospm.archives.detect_archive_format("tool.TAR.GZ")
    == neotales.ospm.archives.ArchiveFormat.TarGz
assert neotales.ospm.archives.is_safe_archive_entry_path("pkg/bin/tool")

pub fn member_ok(path: str) -> () fails { neotales.ospm.core.OspmError } {
    neotales.ospm.archives.validate_archive_entry_path(path)?
}
```

**Resolve release URLs through recipes.** Constructors validate
every field; `api_url`/`download_url` re-validate the finished URL,
so even a hand-built struct literal cannot yield an unsafe URL.
The GitHub/GitLab constructors take a spec struct
(`GitHubRecipeSpec`/`GitLabRecipeSpec`) so the string fields cannot
be transposed.

```blood
let gh = neotales.ospm.archives.GitHubReleaseRecipe.new(
    neotales.ospm.archives.GitHubRecipeSpec {
        owner: "cli", repo: "cli", tag: "v2.40.0",
        asset: "gh_2.40.0_linux_amd64.tar.gz",
    })?
// gh.api_url()?       == "https://api.github.com/repos/cli/cli/releases/tags/v2.40.0"
// gh.download_url()?  == "https://github.com/cli/cli/releases/download/v2.40.0/gh_2.40.0_linux_amd64.tar.gz"

let gl = neotales.ospm.archives.GitLabReleaseRecipe.new(
    neotales.ospm.archives.GitLabRecipeSpec {
        project: "group/sub/tool", tag: "v1.0.0",
        asset: "tool-linux.tar.gz",
        asset_url: "https://gitlab.com/group/sub/tool/-/releases/v1.0.0/downloads/tool-linux.tar.gz",
    })?
// gl.api_url()? == "https://gitlab.com/api/v4/projects/group%2Fsub%2Ftool/releases/v1.0.0"

let direct = neotales.ospm.archives.HttpsArchiveRecipe.new(
    "https://example.com/tool.tar.xz", /* sha256 */ "...")?
// direct.verify_content(bytes)? runs before extraction/persistence

let aqua = neotales.ospm.archives.AquaRecipe.new(
    "owner/tool", "1.4.2",
    "https://example.com/tool/{{.Version}}/tool_{{.Version}}_{{.OS}}_{{.Arch}}.tar.gz")?
// aqua.render_url("linux", "amd64", "tool_1.4.2_linux_amd64.tar.gz")?
//   == "https://example.com/tool/1.4.2/tool_1.4.2_linux_amd64.tar.gz"
```

## Scope notes

What this port deliberately does not do (the Rust crate's
`archive`/`release` features go further): no HTTP fetching, no
OS/arch asset *selection* matching, and no Aqua registry YAML parsing.
It does provide command builders for listing archive entries and
extracting archives, plus `extract_archive_safe`, which validates
member paths before extraction to guard against zip-slip and tar-slip.
`download_command` builds a download command but does not perform the
network request itself. This package composes digest verification,
pre-extraction path validation, and SSRF-safe URL resolution before
any caller makes a request.
`validate_https_url` (in `neotales.ospm.core`) checks the URL and
IP *literals*; a public hostname that resolves to a private address
remains a resolver-layer concern, exactly as in the Rust crate's
pinned-resolver design.

## API overview

- **Digests:** `sha256_hex(bytes)`, `sha512_hex(bytes)`,
  `verify_sha256(bytes, expected_hex)`,
  `verify_sha512(bytes, expected_hex)` — all
  `fails { OspmError }` except the hex encoders; malformed
  expectations → `ParseError`, mismatches → `ChecksumMismatch`.
- **Checksum files:** `parse_checksums_file(text, filename)`
  (accepts 64- and 128-hex entries; missing → `NotFound`, malformed
  or conflicting → `ParseError`), typed wrappers
  `parse_sha256_checksums_file` / `parse_sha512_checksums_file`,
  and one-call `verify_sha256_file` / `verify_sha512_file`.
  `MAX_CHECKSUM_FILENAME_LEN` = 1024.
- **Formats:** `ArchiveFormat` (`TarGz`, `TarXz`, `TarZst`, `Zip`,
  `RawBinary`) with `as_str()` / `is_archive()`;
  `detect_archive_format(filename)` (suffix, query/fragment
  stripped) and `detect_archive_format_from_magic(bytes)`.
- **Member paths:** `validate_archive_entry_path(path)` /
  `is_safe_archive_entry_path(path)` — rejects empty, absolute
  (`/`, `\`, UNC), drive-prefixed (`C:`), NUL/control-bearing,
  `..`-segment, and empty-interior-segment paths on both
  separators; `.` segments and a trailing directory slash are
  tolerated.
- **Archive and download commands:** `list_archive_entries_command`,
  `extract_archive_command`, `extract_archive_safe` (pre-validates
  member paths before extraction), and `download_command` build
  commands; they do not themselves fetch or extract data.
- **Recipes** (all constructors and URL methods
  `fails { OspmError }`; URL problems propagate core's
  `InvalidUrl`/`BlockedHost`, shape problems are `ParseError`):
  - `GitHubReleaseRecipe` + `GitHubRecipeSpec`:
    `new(spec)` (defaults `https://api.github.com` /
    `https://github.com`), `with_api_base`, `with_download_base`,
    `validate`, `api_url`, `download_url`, `format`.
  - `GitLabReleaseRecipe` + `GitLabRecipeSpec`: `new(spec)`
    (default base `https://gitlab.com/api/v4`), `with_api_base`,
    `validate`, `api_url` (project percent-encoded as one segment),
    `download_url` (the validated direct asset URL), `format`.
  - `HttpsArchiveRecipe`: `new(url, expected_sha256)` (digest
    stored lowercase), `validate`, `download_url`, `format`,
    `verify_content(bytes)`.
  - `AquaRecipe`: `new(id, version, url_template)` (version via
    core `VersionSpec`; template must contain a version
    placeholder), `validate`, `render_url(os, arch, asset)` /
    `download_url(os, arch, asset)` (`{{.Version}}`, `{{.OS}}`,
    `{{.Arch}}`, `{{.Asset}}` and lowercase spellings; unknown
    placeholders → `ParseError`), `format(asset)`.

## Develop

```sh
blood test lib/ospm/archives
blood check lib/ospm/archives
blood lint lib/ospm/archives
```
