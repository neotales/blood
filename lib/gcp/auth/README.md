# neotales.gcp.auth

Google Cloud identity for Blood libraries: OAuth2 access-token
acquisition (service-account JWT bearer, authorized-user refresh
token, GCE metadata server, and the `gcloud` CLI) with per-scope
caching, over a plain HTTP/1.1 client. Blood 0.0.19 has no TLS
transport yet, so `https://` endpoints fail closed with
`UnsupportedTls` — never a silent downgrade to plaintext.

## Plaintext HTTP policy (SSRF)

Plaintext HTTP is scoped strictly, because token flows carry
credentials (signed JWT assertions, `client_secret` +
`refresh_token`):

- Token endpoints (service account, authorized user): `http://`
  only for a literal loopback host (`127.0.0.1`-style or `::1`).
  A `token_uri` pointing at any public host is refused with
  `InvalidConfig` before anything is dialled.
- Metadata server: `http://` only for `metadata.google.internal`,
  `metadata`, `169.254.169.254`, a literal loopback host, or
  `localhost` (test emulators). The metadata names are mapped to
  `169.254.169.254` at dial time and `localhost` to `127.0.0.1`
  — no DNS resolution is performed, so callers such as
  `lib/vaults` need no extra `std.sys.Dns` capability; the `Host`
  header keeps the configured name. Every 2xx metadata response
  must carry `Metadata-Flavor: Google`; it is verified before the
  body is trusted.
- Every exchange is bounded: 2s connect timeout, 20s total
  send/read deadline, and a 1 MiB response cap.

Local loopback endpoints (`http://127.0.0.1:<port>`) and the GCE
metadata server (`http://metadata.google.internal`, plain HTTP
by design) are configurable for testing; production Google token
endpoints are HTTPS and will fail closed until TLS lands.

## Credentials

- `ServiceAccountCredential` — RS256 JWT-bearer grant (and
  self-signed JWTs for limited scopes) signed with a
  `neotales.crypto.RsaPrivateKey` from a PKCS#8/PKCS#1 PEM or a
  service-account JSON keyfile; optional domain-wide delegation
  via `with_impersonated_subject`. Construct from PEM with
  `ServiceAccountConfig` (via `ServiceAccountCredential.new`) or
  a parsed key (`from_rsa_key`, `from_json`, `from_file`). Call
  `wipe()` to zeroize held key material when done.
- `AuthorizedUserCredential` — OAuth2 refresh-token grant for
  authorized-user (ADC `gcloud auth login`) credentials. Tokens
  it mints carry its `quota_project_id` (when set) on
  `GcpAccessToken.quota_project_id` for `x-goog-user-project`.
- `MetadataServerCredential` — the GCE metadata server
  (`http://metadata.google.internal`, host overridable via
  `GCE_METADATA_HOST` or a loopback endpoint for tests). Only
  the access-token endpoint is implemented (no `identity`/`email`
  helpers).
- `GcloudCliCredential` — `gcloud auth application-default
  print-access-token` (or `gcloud auth print-access-token`)
  via `neotales.exec.Command`, with injectable mock runners for
  tests. Requested scopes do not alter the command: a `gcloud`
  ADC token's scope is fixed by the logged-in credential.
- `DefaultGcpCredentialChain` — `GOOGLE_APPLICATION_CREDENTIALS`
  file → well-known ADC file → metadata server → `gcloud` CLI
  chain with per-scope `TokenCache` (120s early-refresh window by
  default, at most 1024 entries; concurrent refreshes for one
  scope are not coalesced). Release a chain with
  `DefaultGcpCredentialChain.close` (usually via `defer`).
  Failure policy: an unset source falls through, but an
  explicitly set `GOOGLE_APPLICATION_CREDENTIALS` that fails to
  load is terminal — it is never masked by authenticating under
  a different ambient identity. `InvalidConfig`/`UnsupportedTls`
  from any source are likewise terminal.

Not implemented (fail with `InvalidConfig` until TLS/STS support
lands): Workload Identity Federation (`external_account` ADC
JSON) and IAM impersonation (`impersonated_service_account`).

Credential files are read with a bounded, non-blocking,
regular-file-only, no-follow read (256 KiB cap) and the raw
bytes are zeroized after decoding; a symlink at the final path
component is refused — point the path at the target file
directly (e.g. resolved projected-volume paths).

`GcpAccessToken.describe()` and `GcpAuthError.describe()` never
carry access tokens, private keys, refresh tokens, client
secrets, or JWT assertions. `GcpAuthError.is_retryable(err)`
and `is_missing_credentials(err)` classify failures for callers
(transient I/O and HTTP 429/5xx are retryable).

## Examples

Each snippet runs at a root that provides the host services
(`provide { std.sys.Host } { … }`); `token_at` takes an explicit
epoch so the calls are deterministic in tests.

Service account, from a JSON keyfile:

```blood
provide { std.sys.Host } {
    let cred = neotales.gcp.auth.ServiceAccountCredential.from_file("/path/to/key.json")?
    let tok = cred.token_at([neotales.gcp.auth.DEFAULT_SCOPE.clone()], 1700000000i64)?
    // tok.describe() is "GcpAccessToken { token: [REDACTED], … }"
}
```

Authorized user, from a refresh token:

```blood
provide { std.sys.Host } {
    let cred = neotales.gcp.auth.AuthorizedUserCredential.from_json(
        "{\"type\":\"authorized_user\",\"client_id\":\"…\",\"client_secret\":\"…\",\"refresh_token\":\"…\"}")?
    let tok = cred.token_at([], 1700000000i64)?
}
```

GCE metadata server (default host/account):

```blood
provide { std.sys.Host } {
    let cred = neotales.gcp.auth.MetadataServerCredential.new()
    let tok = cred.token_at([], 1700000000i64)?
    // Loopback emulator: MetadataServerCredential.new().with_endpoint("http://127.0.0.1:8787")
}
```

`gcloud` CLI (application-default credentials):

```blood
provide { std.sys.Host } {
    let cred = neotales.gcp.auth.GcloudCliCredential.new()
    let tok = cred.token_at([], 1700000000i64)?
    // Plain user credentials: GcloudCliCredential.for_print_access_token()
}
```

The standard ADC chain, cached per scope:

```blood
provide { std.sys.Host } {
    let chain = neotales.gcp.auth.DefaultGcpCredentialChain.standard()
    defer neotales.gcp.auth.DefaultGcpCredentialChain.close(move chain)
    let tok = chain.token_at([], 1700000000i64)?
    // A second call with the same scopes is served from cache
    // until the token nears expiry (120s early-refresh window).
}
```

## TLS

`https://` token endpoints fail closed with `UnsupportedTls`
before anything is dialled or signed for the wire: Blood 0.0.19
has no TLS transport, and downgrading a JWT assertion or refresh
token to plaintext HTTP would leak it. Point endpoints at
loopback/plain-HTTP emulators in tests, or at the GCE metadata
server, until a TLS transport lands.

## Tests

```bash
blood test lib/gcp/auth
blood check lib/gcp/auth
blood lint lib/gcp/auth
```

Unit tests cover JWT/PEM/DER strictness, token-response parsing,
credential detection, chain caching and fail-fast explicit-ADC
behaviour, HTTP codec redaction and framing hardening, SSRF
plaintext policy, metadata dial mapping, and error scrubbing;
live tests run a mock token/metadata server over loopback TCP
(`127.0.0.1:0`), including rejection of metadata responses
without the `Metadata-Flavor: Google` header. RSA tests use a
checked-in synthetic RSA-2048 fixture key instead of live key
generation.
