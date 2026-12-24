# neotales.ospm.archives (Blood)

Strict checksum-file parsing and verification, archive format
detection, archive member path-traversal validation, bounded safe
archive extraction, and validated release download recipes (GitHub,
GitLab, direct HTTPS, and Aqua-style URL templates). A Blood port of
the verified-download surface of
[`rs-ospm`'s archives crate](https://github.com/neotales/rs-ospm/tree/dev/archives),
built on `neotales.ospm.core` (`OspmError`, `validate_https_url`),
`neotales.exec`, and Blood `std.crypto` SHA-256/SHA-512. The digest,
checksum-file, format, path, and recipe layers are pure in-memory
resolution and verification — no network is touched there, and every
download URL a recipe can produce is funnelled through
`validate_https_url` — HTTPS only, no embedded credentials, and no
localhost/`.local`/`.internal` or non-global-IP hosts. The command
builders and `extract_archive_safe(_with_options)` are the exception:
they spawn `tar`/`unzip`/`curl` subprocesses (via `neotales.exec`,
with bounded timeouts) and write to disk, and are hardened
accordingly (see *Safe extraction*).

## Install

This package lives at `lib/ospm/archives` in the `neotales/blood`
workspace:

```sh
blood pkg add github:neotales/blood --path lib/ospm/archives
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
duplicates for any name in the file are rejected; identical
duplicates are tolerated; a missing entry is `NotFound`. GNU escaped
lines (leading `\`) are rejected rather than guessed at.

```blood
let sums = "2cf24dba…9824  tool.tar.gz\ne3b0c442…2b855  other.zip\n"
let want = neotales.ospm.archives.parse_sha256_checksums_file(sums, "tool.tar.gz")?
// want == the SHA-256 above, lowercased

pub fn verify_download(bytes: [u8], sums: str) -> () fails { neotales.ospm.core.OspmError } {
    neotales.ospm.archives.verify_sha256_file(bytes, sums, "tool.tar.gz")?
}
```

**Detect formats and vet member paths.** Format detection is by
suffix (`.tar`, `.tar.gz`/`.tgz`, `.tar.xz`/`.txz`,
`.tar.bz2`/`.tbz2`/`.tbz`, `.tar.zst`/`.tzst`, `.zip`, else
`RawBinary`; for URLs only the path after the authority counts, so
`https://example.zip` is raw), with a magic-bytes cross-check for
downloaded content (including `BZh`, empty/spanned ZIP, and the
`ustar` offset). Member paths reject absolute paths, Windows drive
prefixes and any other `:`, UNC roots, `..` segments on either
separator, C0/C1 controls and bidi/format characters, trailing
`.`/space segments, Windows reserved device names (`CON`, `NUL`,
`COM1`, …), and empty interior segments — before extraction, not
during it.

```blood
assert neotales.ospm.archives.detect_archive_format("tool.TAR.GZ")
    == neotales.ospm.archives.ArchiveFormat.TarGz
assert neotales.ospm.archives.detect_archive_format("tool.tar.bz2")
    == neotales.ospm.archives.ArchiveFormat.TarBz2
assert neotales.ospm.archives.is_safe_archive_entry_path("pkg/bin/tool")

pub fn member_ok(path: str) -> () fails { neotales.ospm.core.OspmError } {
    neotales.ospm.archives.validate_archive_entry_path(path)?
}
```

**Resolve release URLs through recipes.** Constructors validate
every field; `api_url`/`download_url` re-validate the finished URL,
so even a hand-built struct literal cannot yield an unsafe URL.
Bases (`api_base`/`download_base`) reject `?query`/`#fragment` and
`//` in the path and lose any trailing `/`. The GitHub/GitLab
constructors take a spec struct (`GitHubRecipeSpec`/`GitLabRecipeSpec`)
so the string fields cannot be transposed. Asset names reject
`?`, `#`, `%`, `:`, spaces, and a leading `-`.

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

**Extract safely.** `extract_archive_safe` (or
`extract_archive_safe_with_options` with an `ExtractOptions`) is the
only extraction entry point that should touch untrusted archives;
the raw `extract_archive_command` builders perform no validation.

```blood
pub fn install(bytes_path: str, dest: str) -> () needs { std.sys.Process, std.sys.Fs } fails { neotales.ospm.core.OspmError } {
    neotales.ospm.archives.extract_archive_safe_with_options(
        bytes_path, dest, neotales.ospm.archives.ArchiveFormat.TarGz,
        neotales.ospm.archives.ExtractOptions {
            strip_components: 1,
            // expected_sha256: "<64 hex>",  // optional digest gate
        })?
}
```

## Safe extraction

`extract_archive_safe_with_options` fails closed at every step and
never touches `dest_dir` until the archive is fully vetted:

1. **Destination walk.** Every existing ancestor of `dest_dir`
   (including itself) is `lstat`ed; a symlink or non-directory
   fails with `ParseError`. The archive must be a regular
   file (not a symlink) within the compressed-size cap
   (default 512 MiB).
2. **Private staging (TOCTOU-proof snapshot).** The archive is
   copied into a private `0700` staging directory beside the
   destination; listing, optional SHA-256 verification
   (`ExtractOptions.expected_sha256`), and extraction all operate
   on that snapshot, so swapping the original file between list
   and extract cannot bypass the checks. The staging tree is
   removed on success and on failure.
3. **Verbose member vetting.** The staged archive is listed with
   member metadata (`tar -tv…` / `unzip -Z -l`, decoded strictly
   as UTF-8 — lossy replacement and literal U+FFFD fail — and
   split without stripping `\r`). Only regular files and
   directories pass: symlinks, hardlinks, FIFOs, devices,
   setuid/setgid (and sticky-regular) modes, and GNU sparse
   markers fail with `ParseError`, as do unsafe paths (see
   above), duplicate member names, more than `max_entries`
   members (default 65,536), members over the per-file cap
   (default 256 MiB), or a total over the total cap (default
   2 GiB). A zero cap in `ExtractOptions` selects the default —
   bounds can be tightened, never switched off.
4. **Staged extraction + re-verification.** Extraction runs into
   a fresh private subdirectory (`tar --force-local
   --no-same-owner --no-same-permissions`, `unzip -q -n` with no
   `-o`; `strip_components` is tar-only — ZIP rejects it), then
   the extracted tree is walked again: any symlink/special file
   or cap violation fails before publishing.
5. **Publish.** When `dest_dir` is absent the verified tree is
   renamed into place; when it exists (as a real directory) a
   full conflict pre-check runs first, so a conflicting file
   fails with `ParseError` before anything in `dest_dir` is
   touched.

All list/extract/download subprocesses carry a bounded timeout
(default 300 s; `ExtractOptions.timeout_ms`).
`list_archive_entries_command` therefore returns a *verbose*
listing command — a breaking change from the earlier name-only
listing. The listing parser assumes the GNU tar layout
(`--force-local`, `--quoting-style=literal`); a BSD tar fails
closed with `CommandFailed` rather than being misparsed.

Command builders additionally: reject archive paths that are
flag-like (leading `-`), contain a `:` before the first separator
(GNU tar remote-archive syntax; a Windows drive root `C:/…` is
allowed), or — for ZIP only — contain unzip glob metacharacters
(`*`, `?`, `[`).

## Scope notes

What this port deliberately does not do (the Rust crate's
`archive`/`release` features go further): no HTTP fetching, no
OS/arch asset *selection* matching, no single-binary selector or
`persist_noclobber` install, and no Aqua registry YAML parsing.
`download_command` builds a hardened `curl` command —
`--disable` first (no `~/.curlrc`), `--proto =https`,
`--proto-redir =https`, `--max-redirs 10`, `--connect-timeout 30`,
`--max-time`, `--max-filesize`, subprocess timeout — but `curl`
re-checks only the redirect *scheme*, never the redirect *host*:
a redirect to a loopback/private/link-local address, or a public
name resolving to one, is **not** blocked. SSRF-safe fetching
needs the caller's own DNS-pinned HTTPS client; do not treat the
curl builder as SSRF protection for untrusted redirect chains.
`validate_https_url` (in `neotales.ospm.core`) likewise checks
the URL and IP *literals*; a public hostname that resolves to a
private address remains a resolver-layer concern, exactly as in
the Rust crate's pinned-resolver design.

## API overview

- **Digests:** `sha256_hex(bytes)`, `sha512_hex(bytes)`,
  `verify_sha256(bytes, expected_hex)`,
  `verify_sha512(bytes, expected_hex)` — all
  `fails { OspmError }` except the hex encoders; malformed
  expectations → `ParseError`, mismatches → `ChecksumMismatch`.
- **Checksum files:** `parse_checksums_file(text, filename)`
  (accepts 64- and 128-hex entries; missing → `NotFound`, malformed
  or conflicting anywhere in the file → `ParseError`), typed
  wrappers `parse_sha256_checksums_file` /
  `parse_sha512_checksums_file`, and one-call `verify_sha256_file`
  / `verify_sha512_file`. `MAX_CHECKSUM_FILENAME_LEN` = 1024.
- **Formats:** `ArchiveFormat` (`Tar`, `TarGz`, `TarXz`, `TarBz2`,
  `TarZst`, `Zip`, `RawBinary`) with `as_str()` / `is_archive()`;
  `detect_archive_format(filename)` (suffix over the URL path,
  query/fragment stripped) and
  `detect_archive_format_from_magic(bytes)` (ZIP incl. empty/
  spanned, gzip, XZ, bzip2, zstd, `ustar` tar).
- **Member paths:** `validate_archive_entry_path(path)` /
  `is_safe_archive_entry_path(path)` — rejects empty, absolute
  (`/`, `\`, UNC), any `:`, drive-prefixed (`C:`), NUL/C0/C1/
  DEL-control, bidi/format, trailing `.`/space-segment,
  Windows-reserved-name, `..`-segment, and empty-interior-segment
  paths on both separators; `.` segments and a trailing
  directory slash are tolerated.
- **Archive and download commands:** `list_archive_entries_command`
  (verbose `tar -tv…` / `unzip -Z -l`, 300 s timeout),
  `extract_archive_command`,
  `extract_archive_command_with_options(…, strip_components)`
  (`tar --no-same-owner --no-same-permissions`, `unzip -n`),
  `download_command`, `download_command_with_options(…,
  DownloadOptions)`. These builders do not themselves fetch or
  extract data.
- **Safe extraction:** `extract_archive_safe(archive, dest,
  format)` and `extract_archive_safe_with_options(archive, dest,
  format, ExtractOptions)` (`needs { Process, Fs }`). Failures:
  `ParseError` (unsafe/oversized archive, symlinked destination,
  …), `ChecksumMismatch` (digest gate), `NotFound` (missing
  archive), `NotAvailable` (missing `tar`/`unzip`),
  `CommandFailed` (tool failure, sanitized stderr), `IoError`.
- **Extraction bounds:** `ExtractOptions` / `ExtractOptions.new()`
  with `DEFAULT_ARCHIVE_SIZE_LIMIT` (512 MiB compressed),
  `DEFAULT_FILE_SIZE_LIMIT` (256 MiB per member),
  `DEFAULT_TOTAL_SIZE_LIMIT` (2 GiB total), `DEFAULT_MAX_ENTRIES`
  (65,536), `DEFAULT_TIMEOUT_MS` (300,000). Zero fields select
  the defaults.
- **Recipes** (all constructors and URL methods
  `fails { OspmError }`; URL problems propagate core's
  `InvalidUrl`/`BlockedHost` — including query/fragment/`//`
  bases — shape problems are `ParseError`, except Aqua's version
  which is `InvalidVersion`):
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
  - `AquaRecipe`: `new(id, version, url_template)` — id is a
    project-shaped path free of `%`; version via core
    `VersionSpec` (`InvalidVersion` on failure); template capped
    at `MAX_TEMPLATE_BYTES` (16 KiB), free of whitespace/controls,
    must contain a version placeholder; template *shape* checks
    beyond that (unknown/unbalanced placeholders) run at render
    time. `validate`, `render_url(os, arch, asset)` /
    `download_url(os, arch, asset)` — single-pass substitution
    (`{{.Version}}`, `{{.OS}}`, `{{.Arch}}`, `{{.Asset}}` and
    lowercase spellings; substituted values are never rescanned;
    unknown, lone-`{`, unbalanced-`}}`, or unterminated
    placeholders → `ParseError`), `format(asset)`.

## Develop

```sh
blood test lib/ospm/archives
blood check lib/ospm/archives
blood lint lib/ospm/archives
```
