# neotales.docker.oci (Blood)

Normalize OCI Distribution references, verify content digests, negotiate
media types, and keep registry credentials separate from the Docker Engine.
A Blood port of [`neotales-oci-distribution`](https://github.com/neotales/rs-docker/tree/dev/oci)
with matching semantics and zero external dependencies (Blood `std` only,
including `std.crypto` SHA-256/SHA-512). This is a policy layer, not an HTTP
client: there is no transport, retry, resumable upload, or mirroring here.

## Install

This package lives at `lib/docker/oci` in the `neotales/blood` workspace:

```sh
blood pkg add github:neotales/blood@v0.1.0 --path lib/docker/oci
```

Examples below are from a consuming package, so names carry the
`neotales.docker.oci.` prefix.

## Image references

`ImageRef.parse` normalizes a reference the way Docker does, with strict
validation instead of silent repair. The registry defaults to
`registry-1.docker.io` (Docker Hub's registry-facing hostname; `docker.io`
and `index.docker.io` fold onto it). A single-component repository on Docker
Hub gains the `library/` prefix. A reference with neither tag nor digest
defaults to the `latest` tag; `parse_explicit` rejects that omission.

User information, query strings, fragments, percent escapes, backslashes,
and path traversal are rejected instead of being carried into a request URL.
Repositories are lowercased and must consist of valid segments
(`[a-z0-9]` runs joined by `.`, `_`/`__`, or `-` runs); tags follow the OCI
grammar; an `@` suffix must be a canonical digest — `app@latest` is an
error, not the tag `latest`.

```blood
pub fn examples() -> neotales.docker.oci.ImageRef fails { neotales.docker.oci.ReferenceError } {
    let reference = neotales.docker.oci.ImageRef.parse("ghcr.io/example/app:2026.11")?
    // reference.registry()   == "ghcr.io"
    // reference.repository() == "example/app"
    // reference.tag()        == .Some("2026.11")
    // reference.digest()     == .None
    // reference.as_str()     == "ghcr.io/example/app:2026.11"
    // reference.manifest_path() == "/v2/example/app/manifests/2026.11"
    let bare = neotales.docker.oci.ImageRef.parse("alpine")?
    // bare.registry()   == "registry-1.docker.io"
    // bare.repository() == "library/alpine"
    // bare.tag()        == .Some("latest")
    reference
}
```

Construct references from parts with `ImageRef.from_parts(registry,
repository, reference)`, `ImageRef.from_tag(...)`, and
`ImageRef.from_digest(...)`. `RegistryEndpoint` models a registry URL with
scheme, host, non-default port, and optional path prefix:

```blood
let endpoint = neotales.docker.oci.RegistryEndpoint.from_parts(
    neotales.docker.oci.RegistryScheme.Http, "localhost", .Some(5000u64), "registry-prefix")?
// endpoint.url() == "http://localhost:5000/registry-prefix/"
// endpoint.request_path("v2/team/app") == "/registry-prefix/v2/team/app"
```

`endpoint.resolve_location(location)` resolves upload locations against the
endpoint and rejects cross-origin, credential-bearing, or fragment-bearing
results, while retaining query parameters (the Distribution upload protocol
puts the final digest there).

## Digests

`Digest` is a canonical `sha256:<hex>` / `sha512:<hex>` value. Parsing is
strict: lowercase hex only, exact length per algorithm, no whitespace, and a
fixed size bound checked before allocation. Compute with
`Digest.compute_sha256(bytes)`, `Digest.compute_sha512(bytes)`, or
`Digest.compute(algorithm, bytes)`; verify bytes-or-header with
`Digest.verify(bytes) -> bool`, `Digest.verify_content(header, bytes)`, and
`Digest.verify_header(header, bytes)`, plus `Digest.check(bytes)` when you
want the expected/actual pair on mismatch.

```blood
let digest = neotales.docker.oci.Digest.compute_sha256(std.bytes.of_str("abc"))
// digest.as_str() == "sha256:ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"
assert digest.verify(std.bytes.of_str("abc"))
assert !digest.verify(std.bytes.of_str("other"))
let verified = neotales.docker.oci.Digest.verify_content(
    .Some(digest.as_str()), std.bytes.of_str("abc"))?
```

## Media types and registry policy

Media type constants cover the OCI and Docker manifest/index types, image
configs, and tar/gzip/zstd layer types (`OCI_IMAGE_MANIFEST`,
`OCI_IMAGE_INDEX`, `DOCKER_MANIFEST_V2`, `OCI_IMAGE_CONFIG`,
`OCI_LAYER_TAR_GZIP`, …). `MediaType.parse` canonicalizes case and
parameters; matching follows RFC 7231 wildcards, and a parameterized range
requires the same parameter values on the candidate.

`AcceptHeader` parses and renders `Accept` headers with the strict `q`
grammar (`0`, `0.5`, `1.000`, … thousandths) and negotiates by specificity
before quality, so an explicit `q=0` exact match excludes a type even when
`*/*;q=1` is present.

`RegistryPolicy` (the crate's `ContentPolicy` in Rust) bundles accepted
media types, a byte bound, whether a `Docker-Content-Digest` header is
mandatory, and an optional registry allow-list:

```blood
let policy = neotales.docker.oci.RegistryPolicy.manifests()
let body = std.bytes.of_str("{}")
let digest = neotales.docker.oci.Digest.compute_sha256(body)
let verified = policy.verify(
    .Some(neotales.docker.oci.OCI_IMAGE_MANIFEST), .Some(digest.as_str()), body)?
// verified.media_type().essence() == OCI_IMAGE_MANIFEST
// verified.digest() == digest
// verified.describe() mentions only media type, digest, and body_len —
// never the body bytes, which may be secret-bearing.
```

Use `RegistryPolicy.new(accepted, max_bytes)` for a custom list,
`RegistryPolicy.blob(max_bytes)` for opaque blobs,
`policy.with_max_bytes(n)` / `.without_digest_header()` /
`.with_allowed_registries([...])` for variants, `policy.accepts_upload(mt)`
for upload checks, and `policy.verify_with_digest(type, expected, header,
bytes)` when the caller already knows the expected digest. Relaxing the
header requirement only relaxes presence: a supplied header is still parsed
and checked.

## Credentials and auth scopes

Registry credentials are deliberately separate from Docker Engine state:
nothing here reads Engine `X-Registry-Auth`, credential helpers, Docker
config, or the process environment. Callers own a
`RegistryCredentialProvider` (an in-memory map keyed by normalized registry)
and hand credentials to a future transport explicitly.

```blood
let credential = neotales.docker.oci.RegistryCredential.try_basic("robot", "registry-token")?
// credential.scheme() == .Basic
// credential.redacted_authorization() == "Basic [REDACTED]"
// credential.describe() never contains the secret (or the username).
// credential.authorization_value() is the explicit escape hatch for
// building an HTTP header — do not log it.
let provider = neotales.docker.oci.RegistryCredentialProvider.new()
provider.insert("ghcr.io", credential)?
```

Bearer tokens reject whitespace/controls (header-injection guard); basic
credentials reject empty parts, controls, and `:` in the username.
`RegistryCredential.from_authorization` parses `Basic`/`Bearer` header
values, and `matches_authorization` compares via fixed-size SHA-256
fingerprints so the comparison loop's length does not depend on the secret.

`AuthScope` binds a normalized registry, optional repository, and action
(`Pull`/`Push`/`Delete`) and renders the standard token scope string
(`repository:example/app:pull`). `parse_auth_challenge(s)` parses
`WWW-Authenticate` values; bearer realms must be HTTPS unless the explicit
`RealmPolicy.AllowInsecureLoopback` policy is chosen for local registries.
Challenge diagnostics report presence and lengths only. `redact_sensitive_text`
scrubs `Bearer …`/`Basic …` tokens and `key=value`/`key: value` assignments
for `token`, `password`, `secret`, `authorization`, and friends before a
string reaches a log line.

## Limits

- No HTTP transport, authentication exchange, retries, resumable uploads,
  mirroring, or Buildx/imagetools behavior. A future transport must consume
  credentials through `RegistryCredentialProvider`, never Engine state.
- Endpoint URL handling is a strict parser for the forms registries use; it
  is not a general URL library (no percent-decoding, no IDNA).
- Secrets are redacted from every diagnostic this package produces, but
  `authorization_value()` returns the real header by design — keep it out of
  logs. Credentials are not zeroized on drop in Blood; treat provider
  lifetime accordingly.
- Blood's `std.crypto` is pre-alpha and unaudited; do not use digest
  verification as a security boundary in production yet.

## Tests

```sh
blood test lib/docker/oci
blood check lib/docker/oci
blood lint lib/docker/oci
```

The suite covers digest canonicalization and header verification, reference
defaulting/rejection rules, endpoint prefix and location handling, media
type matching and `Accept` negotiation, policy verification, credential
validation/redaction, challenge parsing, and provider scoping — mirroring
the Rust crate's conformance cases. Edge coverage includes the manifests
policy accepting OCI indexes and Docker manifest lists (and rejecting
layer/config types), the blob policy's opaque-content path,
quality-ordered negotiation between index and manifest types, SHA-512
header verification against a SHA-256 header, bearer challenges carrying
`error=` parameters (service/scope preserved in the header value but
absent from diagnostics), loopback-realm policy boundaries, provider
entry replacement across pull/push/delete scopes, and
`Authorization:`-assignment redaction.
