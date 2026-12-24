# neotales.aws.auth

Standalone Blood package (`namespace neotales.aws.auth`) providing AWS
authentication primitives:

- **Types & errors** (`types.blood`, `error.blood`): `AwsCredentials`
  (access key id, secret, optional session token, optional expiration
  epoch) and the `AwsAuthError` enum. Every `describe()` redacts the
  secret access key and session token as `[REDACTED]`; error messages
  are built from fixed text and statuses only, never credential values.
  Credential equality compares the secret fields with
  `std.crypto.ct_eq` (constant-time). The secret fields remain plain
  `str` for API compatibility (`str` is not `std.crypto.Wipe`, so they
  cannot be zeroized in place); the signing path wipes its intermediate
  key material instead.
- **SigV4** (`sigv4.blood`): AWS Signature Version 4 header signing and
  presigned URLs using `std.crypto.sha256` / `std.crypto.hmac_sha256` —
  canonical URI/query/headers, payload hashing (including
  `UNSIGNED-PAYLOAD`), string-to-sign, and the four-step signing-key
  derivation, covered by official AWS test-suite known-answer vectors.
  Signing scope is grouped in a `CredentialScope` struct
  (`signing_key`, `sigv4_signature`, `string_to_sign_for`); presigning
  has a struct form (`presign_url_with` / `PresignRequest`, plus
  `presign_url_now`) and a legacy positional `presign_url` kept for
  `neotales.aws.s3` compatibility (the one `swappable_str_params`
  advisory this package carries is allowed in the workspace
  `blood-lint.json` for exactly that wrapper). Header signing rejects
  conflicting pre-existing `Authorization` / `X-Amz-Date` /
  `X-Amz-Content-Sha256` / `X-Amz-Security-Token` headers, malformed
  `amz_date` values, delimiter-laden access key ids, and control
  bytes in header names/values. Non-S3 services canonicalize URIs with
  RFC 3986 normalization + double percent-encoding; S3 single-encodes
  without normalization, per the SigV4 spec.
- **Presigned URL contract**: input paths are *raw* (unencoded) —
  spaces and UTF-8 are percent-encoded into both the canonical URI
  and the returned wire URL, a trailing `/` is preserved, an existing
  `?query` is merged (exactly one `?` in the result), `#fragment`s are
  rejected, reserved `X-Amz-*` collisions (in the URL or
  `extra_query`) are rejected, and `expires_s` must be in
  `1..=604800`. Already-encoded input (`%20`) is treated as a literal
  `%`, so pass raw paths.
- **HTTP/1.1 client** (`http.blood`): plain HTTP over `std.sys.Net`
  (following the `neotales.d1` pattern), with a 3s connect timeout and
  a 20s total non-blocking send/read deadline so unreachable or
  stalling peers fail fast with `Io` instead of hanging. Response
  framing is strict: ASCII-digit decimals only, statuses 100..=599,
  `Transfer-Encoding` accepted only as a sole `chunked` token, CRLF
  required after chunk data and the terminating chunk, head capped at
  64 KiB / 128 headers. The raw response buffer is zeroized after
  parsing. `https://` endpoints fail closed with `UnsupportedTls` —
  this package ships no TLS transport (Blood's bundled TLS 1.3
  packages are early pre-alpha and unaudited, unsuitable for
  production) and the client never silently downgrades to plaintext.
- **Endpoint SSRF guard**: plaintext `http://` credential endpoints
  are accepted only for the link-local metadata/container addresses
  (IMDS `169.254.169.254` / `[fd00:ec2::254]`; ECS/EKS
  `169.254.170.2`, `169.254.170.23`, `[fd00:ec2::23]`) or, when a
  provider is built with `with_allow_http_loopback()`, literal
  loopback hosts (`127.0.0.0/8`, `::1`, `localhost`). Everything else
  over plaintext fails closed with `InvalidConfig`, so IMDS tokens,
  ECS `Authorization` headers, and OIDC JWTs can never be sent in
  cleartext to arbitrary hosts. Userinfo (`@`), fragments, spaces/
  controls, malformed IPv6 authorities, and non-digit ports are
  rejected by `AwsEndpoint.parse`.
- **Providers & chain** (`providers.blood`): `EnvProvider`
  (`AWS_ACCESS_KEY_ID`/`AWS_SECRET_ACCESS_KEY`/`AWS_SESSION_TOKEN`,
  region from `AWS_REGION`/`AWS_DEFAULT_REGION`, from an explicit
  `neotales.os.env.Environment` snapshot or the process env),
  `SharedFilesProvider` (`~/.aws/credentials` + `~/.aws/config` INI,
  respecting `AWS_PROFILE`, `AWS_SHARED_CREDENTIALS_FILE`,
  `AWS_CONFIG_FILE`; duplicate sections merge, duplicate keys are
  last-wins, indented sub-properties are skipped, and a missing home
  directory never falls back to `/.aws/`), `ImdsProvider` (IMDSv2
  token flow against `http://169.254.169.254`, with role/token
  validation and 64 KiB response caps),
  `EcsContainerProvider` (relative URI precedence over full URI,
  resolved against `http://169.254.170.2/`, optional `Authorization`
  token inline or from a file — file wins; a configured-but-empty
  token is an error),
  `WebIdentityProvider` (STS `AssumeRoleWithWebIdentity` form POST +
  XML response scoped to `<AssumeRoleWithWebIdentityResponse>` →
  `<Credentials>`, session token required; non-2xx errors surface
  only allowlisted STS error codes), and
  `DefaultAwsCredentialChain` (Env → SharedFiles → WebIdentity → ECS →
  IMDS) with `Shared<Mutex<…>>` caching, a generation-guarded
  singleflight refresh (concurrent callers share one refresh and its
  failure; a stale fetch never overwrites a newer one), a 120s
  early-refresh window (negative windows clamp to 0), terminal-error
  preservation (`InvalidConfig`/`UnsupportedTls` are never masked
  behind the IMDS tail), and rejection of already-expired fresh
  credentials. Token files are read with
  `read_regular_bounded_nofollow` (64 KiB) and shared files with
  bounded regular-file reads (1 MiB), so FIFOs, devices, and symlinked
  tokens cannot hang or OOM the process. Release a chain with
  `DefaultAwsCredentialChain.close` (usually via `defer`).
- **Known limitations**: no DNS resolution (IP literals and
  `localhost` only — `http://localhost:4566` style loopback works,
  other hostnames fail at dial time); no HTTPS transport (fails
  closed, see above); no retry on transient 5xx; no
  `AWS_EC2_METADATA_DISABLED` / endpoint-mode env handling, STS
  `AssumeRole` (non-web-identity), `credential_process`, or SSO
  providers; WebIdentity defaults to the global STS endpoint.

## Tests

```bash
blood test lib/aws/auth
blood check lib/aws/auth
blood lint lib/aws/auth
```

Unit tests cover the AWS SigV4 KATs, redaction, INI/JSON/XML parsing,
ISO-8601 timestamps, the env and shared-files providers, chain
caching/singleflight error preservation, SSRF allowlists, endpoint
and HTTP-codec hardening, and fail-closed HTTPS; live tests run a mock
IMDS/ECS/STS server over loopback TCP (`127.0.0.1:0`, with the
providers' explicit loopback opt-in).
