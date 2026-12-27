# neotales.docker.oci

Parses OCI image references and validates registry content metadata without performing network requests.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/docker/oci --name neotales.docker.oci
```

No network I/O and no FFI. See [recipes](docs/recipes.md) and the [reference](docs/reference.md).

## What you can do

**Normalize an image reference.** 📦 A single-component Docker Hub name gets the `library/` prefix and a missing tag defaults to `latest`.

```blood
let image = neotales.docker.oci.ImageRef.parse("alpine")?
assert image.repository() == "library/alpine"
assert image.tag() == .Some("latest")
```

**Verify content bytes.** The digest parser and verifier check content integrity without contacting a registry.

```blood
let digest = neotales.docker.oci.Digest.parse("sha256:ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad")?
assert digest.verify(std.bytes.of_str("abc"))
assert neotales.docker.oci.Digest.compute_sha256(std.bytes.of_str("abc")) == digest
```

**Model manifests and indexes.** `ImageManifest`, `ImageIndex`, `ImageConfig`, and `Descriptor` round-trip through JSON with `to_json()` and `from_json(text)`.

## Licence

[MIT](../../../LICENSE.md)
