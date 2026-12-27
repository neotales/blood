# neotales.ospm.archives

Validates checksums and archive paths, then builds safe download and extraction operations for release assets.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/ospm/archives --name neotales.ospm.archives
```

Depends on `neotales.ospm.core` for URL validation and errors, and on `neotales.exec` for the `curl`, `tar`, and `unzip` command builders. Download and extraction builders validate their inputs but do not run anything; the `extract_archive_safe*` functions run the extraction.

## What you can do

**Verify bytes against a digest.** ✨ `sha256_hex` and `sha512_hex` compute digests, and `verify_sha256` / `verify_sha512` compare them. `parse_checksums_file` reads one named entry out of a `sha256sum`-style file.

```blood
let bytes: Vec<u8> = [104u8, 105u8]
let digest = neotales.ospm.archives.sha256_hex(bytes)
neotales.ospm.archives.verify_sha256(bytes, digest)?
```

**Detect the format two ways.** `detect_archive_format` reads the file name or URL path (case-insensitive, query and fragment ignored); `detect_archive_format_from_magic` reads leading bytes and returns `Option<ArchiveFormat>`.

```blood
assert neotales.ospm.archives.detect_archive_format("tool.tar.gz") == .TarGz
assert neotales.ospm.archives.detect_archive_format("tool.zip") == .Zip
assert neotales.ospm.archives.detect_archive_format("tool") == .RawBinary
```

**Build a release download URL.** GitHub, GitLab, Aqua, and raw HTTPS recipes validate every segment before producing a URL. 🔒

```blood
let recipe = neotales.ospm.archives.GitHubReleaseRecipe.new(
    neotales.ospm.archives.GitHubRecipeSpec { owner: "cli", repo: "cli", tag: "v2.40.0", asset: "gh_2.40.0_linux_amd64.tar.gz" })?
assert recipe.format() == .TarGz
let url = recipe.download_url()?
```

**Download and extract with bounds.** `download_command` builds a `curl` argv restricted to HTTPS with size, time, and redirect caps; `extract_archive_safe` lists entries, checks sizes and paths, then extracts. 📦

```blood
let cmd = neotales.ospm.archives.download_command("https://example.com/tool.tar.gz", "/tmp/tool.tar.gz")?
assert cmd.program() == "curl"
```

See the [recipes](docs/recipes.md) for recipe, checksum, download, and extraction patterns, and the [reference](docs/reference.md) for all seven formats and the supported vs not yet supported table.

## Licence

[MIT](../../../LICENSE.md)
