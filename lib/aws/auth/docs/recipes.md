# neotales.aws.auth recipes

Namespace `neotales.aws.auth`. Signing and presigning helpers are pure; the `_now` forms need `std.sys.Clock`. Chain and provider credential calls need the capabilities listed per provider and fail with `AwsAuthError`.

## Sign a request with a fixed timestamp

```blood
pub fn sign_fixed() -> neotales.aws.auth.SignedRequest fails { neotales.aws.auth.AwsAuthError } {
    let creds = neotales.aws.auth.AwsCredentials.new("AKIDEXAMPLE", "example-secret-access-key")
    let req = neotales.aws.auth.SigV4Request.get("/test.txt")
        .with_host("examplebucket.s3.amazonaws.com")
    neotales.aws.auth.sign_request(creds, "us-east-1", "s3", req, "20260101T000000Z")?
}
```

## Sign a POST with a text body and an extra header

```blood
pub fn sign_post() -> neotales.aws.auth.SignedRequest fails { neotales.aws.auth.AwsAuthError } {
    let creds = neotales.aws.auth.AwsCredentials.new("AKIDEXAMPLE", "example-secret-access-key")
    let req = neotales.aws.auth.SigV4Request.post("/submit")
        .with_host("example.com")
        .with_header("Content-Type", "text/plain")
        .with_text_body("hello")
    neotales.aws.auth.sign_request(creds, "us-east-1", "execute-api", req, "20260101T000000Z")?
}
```

`with_body(bytes)` takes raw bytes, `with_query_param(key, value)` adds a query parameter, `with_content_sha256()` pins the payload hash, and `with_unsigned_payload()` sends `UNSIGNED-PAYLOAD` instead. Inspect a signed request without printing secrets:

```blood
let shown = neotales.aws.auth.SignedRequest.describe(signed)
let auth = neotales.aws.auth.SignedRequest.header(signed, "Authorization")
let redacted = neotales.aws.auth.SignedRequest.redacted_headers(signed)
```

## Presign a URL with a fixed timestamp

```blood
pub fn presign_fixed() -> str fails { neotales.aws.auth.AwsAuthError } {
    let creds = neotales.aws.auth.AwsCredentials.new("AKIDEXAMPLE", "example-secret-access-key")
    let scope = neotales.aws.auth.CredentialScope.new("20260101", "us-east-1", "s3")
    let req = neotales.aws.auth.PresignRequest.new(
        scope, "PUT", "https://examplebucket.s3.amazonaws.com/upload.bin",
        "20260101T000000Z", 900u64, [])
    neotales.aws.auth.presign_url_with(creds, req)?
}
```

`presign_url_now(creds, req)` stamps the request from the current clock instead (needs `std.sys.Clock`). Extra query pairs (the last `PresignRequest.new` argument) are merged into the signed query.

## Build credentials with a session token and expiry

```blood
let base = neotales.aws.auth.AwsCredentials.new("AKIDEXAMPLE", "example-secret-access-key")
let with_token = base.with_session_token("session-token-value")
let full = neotales.aws.auth.AwsCredentials.from_parts(
    "AKIDEXAMPLE", "example-secret-access-key", .Some("session-token-value"), .Some(1893456000i64))
assert full.has_session_token()
assert full.is_expired(1893456000i64)
let shown = neotales.aws.auth.AwsCredentials.describe(full)
```

`needs_refresh(creds, now_epoch_s, window_s)` reports whether the cached credentials are inside the refresh window. `with_expiration(move creds, epoch_s)` sets the expiry on an existing value.

## Resolve credentials through the standard chain

```blood
pub fn standard_credentials() -> neotales.aws.auth.AwsCredentials needs { std.sys.Net, std.sys.Fs, std.sys.Env, std.sys.Clock } fails { neotales.aws.auth.AwsAuthError } {
    let chain = neotales.aws.auth.DefaultAwsCredentialChain.standard()
    defer neotales.aws.auth.DefaultAwsCredentialChain.close(move chain)
    chain.credentials()?
}
```

Standard order: `Env`, `SharedFiles`, `WebIdentity`, `EcsContainer`, `Imds`. The chain caches the first success and refreshes inside its window (`DEFAULT_REFRESH_WINDOW_S` = 120 seconds).

## Build a chain over chosen sources only

```blood
pub fn env_only_chain() -> neotales.aws.auth.DefaultAwsCredentialChain {
    neotales.aws.auth.DefaultAwsCredentialChain.new([.Env(neotales.aws.auth.EnvProvider.new())])
}
```

`CredentialSource` variants carry their provider: `.Env(EnvProvider)`, `.SharedFiles(SharedFilesProvider)`, `.WebIdentity(WebIdentityProvider)`, `.EcsContainer(EcsContainerProvider)`, `.Imds(ImdsProvider)`.

## Read credentials from the environment directly

```blood
pub fn env_credentials() -> neotales.aws.auth.AwsCredentials fails { neotales.aws.auth.AwsAuthError } {
    let provider = neotales.aws.auth.EnvProvider.new()
    provider.credentials()?
}
```

The running form needs `std.sys.Env`. `credentials_from_environment(env)` is the pure form over an explicit `neotales.os.env.Environment` value, and `region_from_environment(env)` reads the region the same way.

## Leave the chain defaults alone, or tune the window

```blood
pub fn tuned_chain() -> neotales.aws.auth.DefaultAwsCredentialChain {
    neotales.aws.auth.DefaultAwsCredentialChain.with_refresh_window(
        [.Env(neotales.aws.auth.EnvProvider.new())], 30i64)
}
```

Inspect a chain without resolving anything: `chain.describe()`, `chain.sources()`, `chain.refresh_window_s()`, `chain.cached_credentials()`, `chain.cached_fresh_credentials(now_epoch_s)`. `credentials_at(chain, now)` and `credentials_force_refresh_at(chain, now)` are the time-injected forms.

## Parse shared INI text yourself

```blood
let sections = neotales.aws.auth.parse_ini("[default]\naws_access_key_id = AKIDEXAMPLE\n")
let creds = neotales.aws.auth.credentials_from_ini_texts(
    "[default]\naws_access_key_id = AKIDEXAMPLE\naws_secret_access_key = example-secret-access-key\n",
    "", "default")
```

`resolve_shared_profile(credentials_text, config_text, profile)` returns the resolved `SharedFilesProfile`; `IniSection.get(section, key)` reads one key.

## Parse provider response bodies yourself

```blood
let from_json = neotales.aws.auth.parse_json_credentials("{\"AccessKeyId\":\"AKIDEXAMPLE\",\"SecretAccessKey\":\"example-secret-access-key\"}")?
let from_sts = neotales.aws.auth.parse_sts_credentials("<AssumeRoleWithWebIdentityResponse/>")?
```

`parse_json_credentials` reads ECS/IMDS JSON bodies; `parse_sts_credentials` reads STS XML bodies. Both fail with `AwsAuthError.Protocol` on malformed input.

## Build provider values directly

```blood
let imds = neotales.aws.auth.ImdsProvider.new().with_role("app-role")
let web = neotales.aws.auth.WebIdentityProvider.new("arn:aws:iam::123456789012:role/app", "/var/run/token")
let ecs = neotales.aws.auth.EcsContainerProvider.new("http://169.254.170.2/v2/credentials/task-id")
```

Each provider also has `describe(p)` (secret-free), `from_process_env()` where applicable, and `with_allow_http_loopback()` for loopback test endpoints.
