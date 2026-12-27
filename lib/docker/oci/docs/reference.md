# neotales.docker.oci reference

Package `neotales.docker.oci` is a pure parsing and validation library: image references (`reference.blood`), digests (`digest.blood`), image models (`models.blood`), media-type negotiation and registry policy (`negotiation.blood`), and registry credentials (`auth.blood`). It performs no network requests.

## References

`ImageRef.parse(value)`, `parse_with_default_tag(value)`, `parse_explicit(value)`, `from_tag(registry, repository, tag)`, `from_digest(registry, repository, digest)`, `from_parts(registry, repository, reference)`. Accessors: `registry()`, `repository()`, `tag()` (`Option<str>`), `digest()` (`Option<Digest>`), `kind()` (`ReferenceKind`), `is_digest()`, `as_str()`, `as_url()`, `to_canonical()`, `endpoint()` (`RegistryEndpoint`), `manifest_path()`, `blob_path(digest)`. Defaults: `DEFAULT_REGISTRY` and `DOCKER_HUB_REGISTRY` are both `registry-1.docker.io`; a bare name gains the `library/` prefix and the `latest` tag under `parse`.

## Digests

`Digest.parse(value)`, `compute(algorithm, bytes)`, `compute_sha256(bytes)`, `compute_sha512(bytes)`, `sha256(bytes)`, `sha512(bytes)`, `algorithm()`, `encoded()`, `as_str()`, `to_canonical()`, `verify(bytes)`, `matches(bytes)`, `check(bytes)`, `verify_header(header, bytes)`, `verify_content(header, bytes)`. Algorithms: `DigestAlgorithm.Sha256`, `.Sha512` with `parse(value)`, `as_str()`, `encoded_len()`. Errors: `DigestError.Malformed`, `DigestError.UnsupportedAlgorithm(name)`, `HeaderDigestError.Missing`, `HeaderDigestError.Malformed`, `HeaderDigestError.Mismatch`, `DigestMismatch`. Limits: `MAX_DIGEST_TEXT_LEN` (256), `MAX_ALGORITHM_TEXT_LEN` (16).

## Image models

`Descriptor.new(media_type, digest, size)`, `from_json(text)`, `from_value(v)`, `to_json()`, `to_value()`, `validate()`, `parsed_digest()`, `with_platform(platform)`. `ImageManifest.new(config, layers)`, `ImageIndex.new(manifests)`, `ImageConfig.new()`, each with `from_json` / `from_value` / `to_json` / `to_value` / `validate`. `Platform.new(architecture, os)`, `from_value(v)`, `to_value()`, `validate()`. Errors: `ImageModelError.Malformed`, `InvalidDigest`, `InvalidSize`, `InvalidMediaType`, reported through `message()`.

## Negotiation and policy

Media type constants include `OCI_IMAGE_MANIFEST`, `OCI_IMAGE_INDEX`, `OCI_ARTIFACT_MANIFEST`, `OCI_IMAGE_CONFIG`, `OCI_LAYER_TAR`, `OCI_LAYER_TAR_GZIP`, `OCI_LAYER_TAR_ZSTD`, `OCI_EMPTY_JSON`, `DOCKER_MANIFEST_V2`, `DOCKER_IMAGE_MANIFEST`, `DOCKER_MANIFEST_LIST`, `DOCKER_IMAGE_CONFIG`, `DOCKER_LAYER_TAR_GZIP`, and `OCTET_STREAM`. `MediaType.parse(value)`, `constant(value)`, `as_str()`, `essence()`, `parameter(name)`, `matches(candidate)`, `is_exact()`, `specificity()`. `AcceptHeader.parse(value)`, `from_entries(entries)`, `entries()`, `negotiate(response)`, `to_header_value()`; `AcceptEntry.new(media_type)`, `with_quality(media_type, quality)`, `media_type()`, `quality()`. `RegistryPolicy.default()`, `manifests()`, `blob(max_bytes)`, `new(accepted, max_bytes)`, `accept_header()`, `accepted_media_types()`, `accepts_upload(media_type)`, `allows_registry(registry)`, `allowed_registries()`, `with_allowed_registries(registries)`, `max_bytes()`, `with_max_bytes(max_bytes)`, `require_digest_header()`, `without_digest_header()`, `verify(content_type, docker_content_digest, bytes)`, `verify_with_digest(content_type, expected, docker_content_digest, bytes)`, returning `VerifiedContent` (`digest()`, `media_type()`, `content()`, `into_content()`, `len()`, `is_empty()`, `describe()`). Errors: `NegotiationError` with `message()`.

## Credentials

Schemes: `CredentialScheme.Basic`, `.Bearer` with `parse(value)` and `as_str()`. Credentials: `RegistryCredential.basic(username, password)`, `try_basic`, `bearer(token)`, `try_bearer`, `from_authorization(value)`, `authorization_value()`, `redacted_authorization()`, `describe()`, `scheme()`, `username()`, `has_secret()`, `matches_authorization(value)`, `wipe()`. Challenges: `AuthChallenge.Basic { realm }`, `AuthChallenge.Bearer { realm, service, scope }` with `scheme()`, `realm()`, `describe()`, `to_header_value()`; parsers `parse_auth_challenge`, `parse_auth_challenge_with_policy`, `parse_auth_challenges`, `parse_auth_challenges_with_policy`. Scopes: `AuthScope.new(registry, repository, action)`, `from_ref(reference, action)` with `AuthAction.Pull`, `.Push`, `.Delete`, plus `describe()` and `scope_string()`. Token flow: `BearerTokenRequest.new(realm, service, scope)`, `from_challenge(challenge)`, `token_url()`, `url()`, `query_string()`; `BearerTokenResponse.new(token, expires_in)`, `parse_bearer_token_response(text)`, `credential()`, `describe()`. `RegistryCredentialProvider.new()`, `insert(registry, credential)`, `credential_for(registry)`, `credential_for_scope(scope)`, `registries()`, `contains(registry)`. `redact_sensitive_text(value)` scrubs secret-looking text. Errors: `CredentialError` with `message()`. Limits include `MAX_CREDENTIAL_BYTES` (8192) and `MAX_CHALLENGE_HEADER_BYTES` (8192).

## Supported vs not yet supported

| Supported | Not yet supported |
| --- | --- |
| Image reference parsing and normalization (tag and digest forms) | Pulling or pushing content (no network I/O in this package) |
| SHA-256 and SHA-512 digest parse, compute and verify | Other digest algorithms (rejected as unsupported) |
| Manifest, index, config and descriptor JSON models | Registry HTTP clients; use a transport package for requests |
| Accept negotiation and `RegistryPolicy` response verification | Token fetching from a live auth service |
| Basic and Bearer challenge parsing, scopes, credential storage and redaction | Non-HTTPS realms except loopback under `AllowInsecureLoopback` |
