# neotales.azure.auth

Azure identity for Blood libraries: Entra ID token acquisition with
per-scope caching, over a plain HTTP/1.1 client.

> **Pre-alpha / unaudited.** Blood and its bundled crypto/TLS
> packages are early pre-alpha and must not be used in production.
> Blood does ship `tls`/`tls.io`/`http` (TLS 1.3) packages, but
> they are unaudited and are **not** wired into this package:
> `https://` endpoints fail closed with `UnsupportedTls` — never a
> silent downgrade to plaintext. Until an audited TLS transport
> is wired in, use this package only against loopback test
> doubles and the link-local IMDS endpoint, exactly as the
> plaintext policy below allows.

## Plaintext HTTP policy (SSRF guard)

Plaintext `http://` can carry client secrets, JWT assertions,
identity headers, and Arc challenge keys, so it is restricted by
flow (`PlainHttpPolicy`):

- **Entra** (client secret / certificate / workload identity):
  literal loopback hosts only (`127.0.0.1`-style or `::1`).
- **VM IMDS**: the exact link-local address `169.254.169.254`,
  or literal loopback (test doubles).
- **App Service / Azure Arc**: literal loopback or `localhost`
  (mapped to `127.0.0.1` at dial time — the platform convention
  `http://localhost:40342/...` works; no general DNS resolution
  is performed in the credential path).

Endpoints with userinfo (`@`), `#fragment`s, control bytes, or
non-digit ports are rejected at parse time. Exchanges are
bounded: 2s connect timeout, 20s total deadline, 1 MiB response
cap, strict HTTP/1.1 framing (CRLF chunked encoding, sole
`chunked` transfer-encoding, consistent `Content-Length`,
status 100..=599).

## Credentials

- `ClientSecretCredential` — OAuth2 `client_credentials` grant.
- `ClientCertificateCredential` — RFC 7523 RS256 `client_assertion`
  with `x5t` / `x5t#S256` thumbprints; key from PKCS#8/PKCS#1 PEM
  (`from_pem` with a `ClientCertificatePemInput`) or
  `neotales.crypto.RsaPrivateKey` + certificate DER, or a PEM file
  (`from_certificate_path`). No `.pfx` (PKCS#12), encrypted
  PKCS#8 (`AZURE_CLIENT_CERTIFICATE_PASSWORD`), or `x5c` chain
  support.
- `WorkloadIdentityCredential` — federated token file exchange.
  The token file is read through a bounded regular-file read
  that *follows* symlinks, because Kubernetes projected volumes
  present the token via symlinks.
- `EnvironmentCredential` — dispatches on `AZURE_TENANT_ID`,
  `AZURE_CLIENT_ID`, `AZURE_CLIENT_SECRET`,
  `AZURE_CLIENT_CERTIFICATE_PATH`, `AZURE_FEDERATED_TOKEN_FILE`, and
  `AZURE_AUTHORITY_HOST`, from a snapshot or the process env.
- `ManagedIdentityCredential` — all three MSI flows: VM IMDS
  (`Metadata: true`), App Service / Container Apps
  (`X-IDENTITY-HEADER`), and Azure Arc 401 challenge-response
  (challenge file validated under an allowed directory, default
  `/var/opt/azcmagent/tokens`, and read with `nofollow` so a
  planted symlink cannot escape it).
- `AzureCliCredential` — `az account get-access-token` via
  `neotales.exec.Command`, with an injectable mock runner for
  tests. The program must be `az`/`az.cmd` or a clean absolute
  path, resolved over absolute `PATH` entries only; output is
  capped at 256 KiB with stderr discarded. **It never runs
  implicitly**: `DefaultAzureCredential.standard()` excludes it —
  opt in explicitly with `.with_azure_cli(...)`.
- `DefaultAzureCredential` — Environment → Managed Identity chain
  with per-scope `TokenCache`, singleflight refresh (concurrent
  callers share one refresh per scope), and a 120s early-refresh
  window by default. Terminal configuration/TLS errors surface
  immediately; missing credentials fall through.

## Usage

```blood
let chain = DefaultAzureCredential.standard()
defer DefaultAzureCredential.close(move chain)
let tok = chain.token("https://vault.azure.net/.default")?
// tok.token is the bearer string; tok.describe() never carries it.
```

`TokenCache` and `DefaultAzureCredential` hold linear shared
handles: release them with `close()` (usually via `defer ...close(move ...)`)
on every exit path. Secret-bearing credentials offer `wipe()`
(`ClientSecretCredential.wipe`, `ClientCertificateCredential.wipe`,
`WorkloadIdentityCredential.wipe`) to zeroize key material in
place; do not use a credential after wiping it.

`AccessToken.describe()` and `AzureAuthError.describe()` never
carry tokens, client secrets, JWT assertions, identity headers,
or Arc challenge keys (error messages are additionally scrubbed
for credential shapes, including quoted and JSON forms).
`AzureAuthError.is_retryable()` / `is_missing_credentials()`
classify failures without parsing message prose.

## Tests

```bash
blood test lib/azure/auth   # unit + live loopback mock tests
blood check                 # workspace-wide type/effect check
blood lint lib/azure/auth   # advisories
```
