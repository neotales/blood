# neotales.docker.oci (Blood)

Normalize OCI Distribution references, verify content digests, negotiate
media types, and keep registry credentials separate from the Docker Engine.
A Blood port of [`neotales-oci-distribution`](https://github.com/neotales/rs-docker/tree/dev/oci)
following its semantics closely (with a few deliberate, documented
differences noted below) and zero external dependencies (Blood `std` only,
including `std.crypto` SHA-256/SHA-512). This is a policy layer, not an HTTP
client: there is no transport, retry, resumable upload, or mirroring here.

## Install

This package lives at `lib/docker/oci` in the `neotales/blood` workspace
(there is no published release tag yet; consume it from the workspace):

```sh
blood pkg add github:neotales/blood --path lib/docker/oci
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
Raw reference and endpoint input over 2048 bytes (`MAX_ENDPOINT_TEXT_LEN`)
is rejected up front. Hosts are canonicalized strictly: trailing dots are
stripped before validation, bracketed IPv6 literals and all-numeric dotted
hosts must parse as IP addresses (and are re-rendered canonically, so
`[0:0:0:0:0:0:0:1]` becomes `[::1]`), zone IDs are rejected, and port `0`
is invalid.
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
puts the final digest there). Relative locations resolve against the
endpoint's path prefix (`base_path`); absolute-path locations resolve
against the origin root. Protocol-relative (`//host/...`) and non-HTTP(S)
scheme (`javascript:...`, `ftp:...`) locations are `ForeignOrigin`, as are
absolute URLs whose scheme, host, or effective port differs; absolute URLs
are rendered with a canonical authority. Dot segments are normalized
(clamped at the root). Raw whitespace, backslashes, fragments, and locations
over 2048 bytes are rejected; an `@` inside a query value is retained.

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
requires the same parameter values on the candidate. `MediaType.constant`
is a checked alias for `parse` (it fails with `NegotiationError` on invalid
input; there is no silent-repair fallback).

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
and checked. `with_allowed_registries` fails with `ReferenceError` for an
empty or invalid entry (including one carrying a path) instead of storing
it raw, and deduplicates entries. Allow-list matching is keyed by scheme,
host, and port: `http://ghcr.io:80` and `ghcr.io/evil/path` never match an
allow-listed `ghcr.io` (HTTPS) entry, while an explicitly HTTP entry such
as `http://localhost:5000` matches only that HTTP endpoint.

## Credentials and auth scopes

Registry credentials are deliberately separate from Docker Engine state:
nothing here reads Engine `X-Registry-Auth`, credential helpers, Docker
config, or the process environment. Callers own a
`RegistryCredentialProvider` (an in-memory map keyed by normalized registry
scheme, host, and port) and hand credentials to a future transport
explicitly. A scheme-less registry key means HTTPS.

```blood
let credential = neotales.docker.oci.RegistryCredential.basic("robot", "registry-token")?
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
values (the decoded basic buffer is wiped; `MAX_AUTHORIZATION_BYTES`
accommodates a maximum-size username/password pair), and
`matches_authorization` compares via fixed-size SHA-256 fingerprints
streamed through `std.crypto.Sha256` and compared with
`std.crypto.ct_eq_fixed` — fingerprints cover scheme, username, and
secret, so there is no early exit on a username mismatch and the
comparison length does not depend on the secret.

`AuthScope` binds a normalized registry, optional repository, and action
(`Pull`/`Push`/`Delete`) and renders the standard token scope string
(`repository:example/app:pull`). `parse_auth_challenge(s)` parses
`WWW-Authenticate` values byte-wise (multi-byte UTF-8 in quoted parameters
does not trap; backslash-escaped quotes do not split challenges; duplicate
parameter keys, unterminated quotes, invalid/oversized keys, and values
over 2048 bytes are rejected, and a tab may separate scheme from
parameters). Rendering a hand-built `AuthChallenge` escapes quotes and
backslashes and replaces control characters — including CR/LF — with
`_`, so no header injection is possible. Bearer realms must be HTTPS with
a validated authority (no fragments, userinfo, backslashes, or whitespace)
unless the explicit `RealmPolicy.AllowInsecureLoopback` policy is chosen
for local registries; loopback means `localhost` (trailing dot allowed),
an IPv4 address in `127.0.0.0/8`, or `[::1]` — names such as
`127.evil.com` are not loopback. The returned realm is normalized
(lowercase scheme, canonical authority).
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
  logs. Temporary secret buffers are wiped (`finish_into_wipe` for
  fingerprints, `std.mem.volatile_zero` for decoded basic credentials), but
  stored credentials are not zeroized on drop in Blood; treat provider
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
validation/redaction, challenge parsing, and provider scoping — aligned
with the Rust crate's conformance cases, plus regression tests for the
security fixes in this port (loopback-realm boundaries including
`127.evil.com` and `[::1]`, UTF-8/CRLF challenge quoting, escaped-quote
challenge injection, duplicate/unterminated/oversized challenge
parameters, tab-separated schemes, foreign-scheme and protocol-relative
upload locations, `base_path`-relative resolution with dot-segment
normalization, scheme/path-sensitive registry keys, trailing-dot and
IP-literal host canonicalization, port `0`, strict `q=` grammar including
`+0.5`, constant-time credential matching with a maximum-size Basic
round-trip, bounded image-reference input, and non-repairing media-type
constants). Edge coverage also includes the manifests policy accepting OCI
indexes and Docker manifest lists (and rejecting layer/config types), the
blob policy's opaque-content path, quality-ordered negotiation between
index and manifest types, SHA-512 header verification against a SHA-256
header, bearer challenges carrying `error=` parameters (service/scope
preserved in the header value but absent from diagnostics except for
lengths), provider entry replacement across pull/push/delete scopes, and
`Authorization:`-assignment redaction.
