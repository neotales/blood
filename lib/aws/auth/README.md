# neotales.aws.auth

Standalone Blood package (`namespace neotales.aws.auth`) providing AWS
authentication primitives:

- **Types & errors** (`types.blood`, `error.blood`): `AwsCredentials`
  (access key id, secret, optional session token, optional expiration
  epoch) and the `AwsAuthError` enum. Every `describe()` redacts the
  secret access key and session token as `[REDACTED]`; error messages
  are built from fixed text and statuses only, never credential values.
- **SigV4** (`sigv4.blood`): AWS Signature Version 4 header signing and
  presigned URLs using `std.crypto.sha256` / `std.crypto.hmac_sha256` —
  canonical URI/query/headers, payload hashing (including
  `UNSIGNED-PAYLOAD`), string-to-sign, and the four-step signing-key
  derivation, covered by official AWS test-suite known-answer vectors.
- **HTTP/1.1 client** (`http.blood`): plain HTTP over `std.sys.Net`
  (following the `neotales.d1` pattern). `https://` endpoints fail
  closed with `UnsupportedTls` — Blood 0.0.19 has no TLS transport and
  the client never silently downgrades to plaintext.
- **Providers & chain** (`providers.blood`): `EnvProvider`
  (`AWS_ACCESS_KEY_ID`/`AWS_SECRET_ACCESS_KEY`/`AWS_SESSION_TOKEN`,
  region from `AWS_REGION`/`AWS_DEFAULT_REGION`, from an explicit
  `neotales.os.env.Environment` snapshot or the process env),
  `SharedFilesProvider` (`~/.aws/credentials` + `~/.aws/config` INI,
  respecting `AWS_PROFILE`, `AWS_SHARED_CREDENTIALS_FILE`,
  `AWS_CONFIG_FILE`), `ImdsProvider` (IMDSv2 token flow against
  `http://169.254.169.254` or a loopback override),
  `EcsContainerProvider` (relative URI precedence over full URI,
  resolved against `http://169.254.170.2/`, optional
  `Authorization` token inline or from a file), `WebIdentityProvider`
  (STS `AssumeRoleWithWebIdentity` form POST + XML response), and
  `DefaultAwsCredentialChain` (Env → SharedFiles → WebIdentity → ECS →
  IMDS) with `Shared<Mutex<…>>` caching and a 120s early-refresh
  window. Release a chain with `DefaultAwsCredentialChain.close`
  (usually via `defer`).

## Tests

```bash
blood test lib/aws/auth
blood check lib/aws/auth
blood lint lib/aws/auth
```

Unit tests cover the AWS SigV4 KATs, redaction, INI/JSON/XML parsing,
ISO-8601 timestamps, and chain caching; live tests run a mock
IMDS/ECS/STS server over loopback TCP (`127.0.0.1:0`).
