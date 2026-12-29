# neotales.docker.oci recipes

Examples use Blood 0.0.26 and the exported API of `neotales.docker.oci`. Tests live in `src/oci_tests.blood`.

## Parse and normalize image references

```blood
let reference = neotales.docker.oci.ImageRef.parse("ALPINE")?
assert reference.registry() == "registry-1.docker.io"
assert reference.repository() == "library/alpine"
assert reference.tag() == .Some("latest")
assert reference.to_canonical() == "registry-1.docker.io/library/alpine:latest"
```

Other accessors: `digest()` (`Option<Digest>`), `kind()`, `is_digest()`, and `as_str()`.

Other constructors: `ImageRef.parse_with_default_tag(value)`, `ImageRef.parse_explicit(value)` (requires an explicit tag or digest), `ImageRef.from_tag(registry, repository, tag)`, `ImageRef.from_digest(registry, repository, digest)`, and `ImageRef.from_parts(registry, repository, reference)`. Registry paths come from `manifest_path()` and `blob_path(digest)`. Parse failures use `ReferenceError` (`EmptyReference`, `InvalidRepository`, `InvalidTag`, `CredentialsInUrl`, and others).

## Compute and verify digests

```blood
let digest = neotales.docker.oci.Digest.compute_sha256(std.bytes.of_str("abc"))
assert digest.as_str() == "sha256:ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"
assert digest.verify(std.bytes.of_str("abc"))
assert !digest.verify(std.bytes.of_str("other"))
assert digest.matches(std.bytes.of_str("abc"))
let parsed = neotales.docker.oci.Digest.parse(digest.as_str())?
assert parsed.algorithm() == .Sha256
assert parsed.encoded().len() == 64u64
```

SHA-512 works through `Digest.compute_sha512(bytes)` and `Digest.sha512(bytes)`; the generic form is `Digest.compute(algorithm, bytes)` with `DigestAlgorithm.Sha256` or `.Sha512`, parsed from text with `DigestAlgorithm.parse(value)`.

Header checks fail closed:

```blood
let checked = neotales.docker.oci.Digest.verify_content(.Some(digest.as_str()), std.bytes.of_str("abc"))?
digest.verify_header(.Some(digest.as_str()), std.bytes.of_str("abc"))?
let exact = digest.check(std.bytes.of_str("abc"))?
```

`verify_content` fails `HeaderDigestError.Missing` when the header is absent and `Malformed` or `Mismatch` otherwise. `check` returns the digest or a `DigestMismatch` carrying expected and actual values.

## Build and validate a manifest

```blood
let config = neotales.docker.oci.Descriptor.new(
    neotales.docker.oci.OCI_IMAGE_CONFIG,
    "sha256:ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad",
    3u64)?
let layer = neotales.docker.oci.Descriptor.new(
    neotales.docker.oci.OCI_LAYER_TAR_GZIP,
    neotales.docker.oci.Digest.compute_sha256(std.bytes.of_str("layer")).as_str(),
    5u64)?
let manifest = neotales.docker.oci.ImageManifest.new(config, [layer])
assert manifest.validate()
let text = manifest.to_json()
let round_trip = neotales.docker.oci.ImageManifest.from_json(text)?
```

`Descriptor.new(media_type, digest, size)` validates the digest text. `Descriptor.parsed_digest()` returns the parsed `Digest`, `Descriptor.with_platform(platform)` attaches a `Platform`, and `Platform.new(architecture, os)` builds a platform value. `ImageIndex.new(manifests)` builds a multi-arch index; `ImageConfig.new()` starts an empty config. Each model validates with `validate()` and converts with `to_value()` / `from_value(v)`.

## Negotiate media types

```blood
let header = neotales.docker.oci.AcceptHeader.parse("application/vnd.oci.image.manifest.v1+json")?
let media = neotales.docker.oci.MediaType.parse(neotales.docker.oci.OCI_IMAGE_MANIFEST)?
assert header.negotiate(media) != .None
```

`AcceptEntry.new(media_type)`, `AcceptEntry.with_quality(media_type, quality)`, and `AcceptHeader.from_entries(entries)` build headers in code. `RegistryPolicy.default()`, `RegistryPolicy.manifests()`, and `RegistryPolicy.blob(max_bytes)` return preset policies; `policy.verify(content_type, docker_content_digest, bytes)` checks a response body against the policy and returns `VerifiedContent`.

## Handle registry auth challenges

```blood
let challenge = neotales.docker.oci.parse_auth_challenge("Bearer realm=\"https://auth.example/token\",service=\"registry\"")?
let request = neotales.docker.oci.BearerTokenRequest.from_challenge(challenge)?
let cred = neotales.docker.oci.RegistryCredential.bearer("example-token")?
assert cred.describe().contains("Bearer")
```

`parse_auth_challenges(value)` parses several challenges from one header. `parse_auth_challenge_with_policy(value, policy)` applies a `RealmPolicy` (`.RequireHttps` by default, or `.AllowInsecureLoopback`). Credentials come from `RegistryCredential.basic(username, password)`, `RegistryCredential.bearer(token)`, or `RegistryCredential.from_authorization(value)`; `redacted_authorization()` and `describe()` never print the secret, and `wipe()` clears it. `BearerTokenResponse.new(token, expires_in)` plus `parse_bearer_token_response(text)` handle token-service replies, and `RegistryCredentialProvider` stores per-registry credentials (`new()`, `insert`, `credential_for`, `credential_for_scope`, `registries()`, `contains`).
