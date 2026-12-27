# neotales.gcp.auth recipes

Namespace `neotales.gcp.auth`. Chain `token` needs `std.sys.Net`, `std.sys.Fs`, `std.sys.Env`, `std.sys.Process`, `std.sys.Clock`; the `_at` forms take an explicit epoch and drop `Clock`. All token calls fail with `GcpAuthError`.

## Acquire a token through the standard chain

```blood
pub fn cloud_token() -> neotales.gcp.auth.GcpAccessToken needs { std.sys.Net, std.sys.Fs, std.sys.Env, std.sys.Process, std.sys.Clock } fails { neotales.gcp.auth.GcpAuthError } {
    let chain = neotales.gcp.auth.DefaultGcpCredentialChain.standard()
    defer neotales.gcp.auth.DefaultGcpCredentialChain.close(move chain)
    chain.token(["https://www.googleapis.com/auth/cloud-platform"])?
}
```

Standard order: `FromEnvironmentVariable` (the `GOOGLE_APPLICATION_CREDENTIALS` file, detected by type), `FromWellKnownFile` (the ADC file under the cloud-sdk config directory), `MetadataServer`, `GcloudCli`. An explicitly configured credentials file that fails to load is terminal rather than silently falling through to another identity. Credential files are bounded regular-file reads; symlinks at the final path component are refused.

## One scope at a time, and forced refresh

```blood
pub fn scoped_token(chain: neotales.gcp.auth.DefaultGcpCredentialChain) -> neotales.gcp.auth.GcpAccessToken needs { std.sys.Net, std.sys.Fs, std.sys.Env, std.sys.Process, std.sys.Clock } fails { neotales.gcp.auth.GcpAuthError } {
    chain.token_for_scope("https://www.googleapis.com/auth/cloud-platform")?
}

pub fn forced(chain: neotales.gcp.auth.DefaultGcpCredentialChain, now: i64) -> neotales.gcp.auth.GcpAccessToken needs { std.sys.Net, std.sys.Fs, std.sys.Env, std.sys.Process } fails { neotales.gcp.auth.GcpAuthError } {
    chain.token_force_refresh_at([], now)?
}
```

Tokens are cached per scope set with a default 120-second refresh window. `cached_token(chain, scopes)`, `cached_fresh_token(chain, scopes, now)`, and `cached_token_for_scope(chain, scope)` inspect the cache; `invalidate(chain, scopes)`, `invalidate_scope(chain, scope)`, and `clear_cache(chain)` drop entries.

## Build a chain over chosen sources

```blood
pub fn file_only_chain(path: str) -> neotales.gcp.auth.DefaultGcpCredentialChain {
    neotales.gcp.auth.DefaultGcpCredentialChain.new([.FromFile(path)])
}
```

`GcpCredentialSource` variants: `FromEnvironmentVariable`, `FromWellKnownFile`, `FromFile(str)`, `ServiceAccount(ServiceAccountCredential)`, `AuthorizedUser(AuthorizedUserCredential)`, `MetadataServer(MetadataServerCredential)`, `GcloudCli(GcloudCliCredential)`. `DefaultGcpCredentialChain.with_refresh_window(sources, refresh_window_s)` tunes the window.

## Load a service-account credential from JSON

```blood
pub fn service_account(json: str) -> neotales.gcp.auth.ServiceAccountCredential fails { neotales.gcp.auth.GcpAuthError } {
    neotales.gcp.auth.ServiceAccountCredential.from_json(json)?
}

pub fn service_account_token(cred: neotales.gcp.auth.ServiceAccountCredential) -> neotales.gcp.auth.GcpAccessToken needs { std.sys.Net, std.sys.Clock } fails { neotales.gcp.auth.GcpAuthError } {
    cred.token([])?
}
```

`from_file(path)` reads the file (needs `Fs`). With a parsed RSA key instead: `ServiceAccountCredential.from_rsa_key(client_email, private_key, private_key_id, token_uri)`. Builders: `with_subject`, `with_impersonated_subject`, `with_project_id`, `with_token_uri`. `wipe(mut cred)` clears held key material.

## Build JWT assertions for a service account

```blood
pub fn assertion(cred: neotales.gcp.auth.ServiceAccountCredential, now: i64) -> str fails { neotales.gcp.auth.GcpAuthError } {
    cred.jwt_bearer_assertion_at(["https://www.googleapis.com/auth/cloud-platform"], now)?
}

pub fn self_signed(cred: neotales.gcp.auth.ServiceAccountCredential, now: i64) -> str fails { neotales.gcp.auth.GcpAuthError } {
    cred.build_self_signed_jwt_at("https://example.com/api", now)?
}
```

The JWT-bearer grant (`JWT_BEARER_GRANT_TYPE`) is what `token` exchanges; self-signed JWTs target a specific audience instead.

## Load an authorized-user credential (ADC user type)

```blood
pub fn user_token() -> neotales.gcp.auth.GcpAccessToken needs { std.sys.Net, std.sys.Clock } fails { neotales.gcp.auth.GcpAuthError } {
    let cred = neotales.gcp.auth.AuthorizedUserCredential.new("client-id", "client-secret-value", "refresh-token-value")
    cred.token([])?
}
```

`from_json(text)` and `from_file(path)` load the `authorized_user` type; builders: `with_quota_project_id`, `with_token_uri`. The default token URI is `DEFAULT_TOKEN_URI` (`https://oauth2.googleapis.com/token`).

## Detect a credential file and call token on the result

```blood
pub fn detected_token(path: str, now: i64) -> neotales.gcp.auth.GcpAccessToken needs { std.sys.Fs, std.sys.Net } fails { neotales.gcp.auth.GcpAuthError } {
    let detected = neotales.gcp.auth.credential_from_json_file(path)?
    detected.token_at([], now)?
}
```

`DetectedCredential` variants: `ServiceAccount(...)` and `AuthorizedUser(...)`, each with a `token_at` form. `detect_credential_from_json(text)` is the same detection over in-memory text, and `credential_kind_from_json_text(text)` returns just the kind string.

## Metadata server directly

```blood
pub fn metadata_token() -> neotales.gcp.auth.GcpAccessToken needs { std.sys.Net, std.sys.Env, std.sys.Clock } fails { neotales.gcp.auth.GcpAuthError } {
    let cred = neotales.gcp.auth.MetadataServerCredential.new()
    cred.token([])?
}
```

Builders: `with_account`, `with_service_account` (alias form), `with_host`, `with_endpoint`, and `from_process_env()` for environment-derived settings. `metadata_url(cred, scopes)` and `token_url(cred, scopes)` show the request URL without sending it.

## gcloud CLI directly

```blood
pub fn gcloud_token() -> neotales.gcp.auth.GcpAccessToken needs { std.sys.Process, std.sys.Clock } fails { neotales.gcp.auth.GcpAuthError } {
    let cred = neotales.gcp.auth.GcloudCliCredential.for_print_access_token()
    cred.token([])?
}
```

Alternatives: `new()` / `for_application_default()` (ADC mode), `with_program(program)`, `with_adc(true)`. `command_args(cred)` shows the exact argv. For tests, `with_mock_output(stdout)` and `with_mock_runner(stdout, code)` stub the subprocess.

## Check a token without printing it

```blood
let token = neotales.gcp.auth.GcpAccessToken.new("opaque-token-value", 1893456000i64)
assert token.is_expired(1893456000i64)
assert token.needs_refresh(1893450000i64, 120i64)
let shown = token.describe()
```

`GcpAccessToken.new_with_type(token, expires, token_type)` sets a non-default type; `with_quota_project_id` attaches the quota project. Scope helpers: `normalize_scopes`, `parse_scopes(text)`, `scopes_to_string`, `scopes_to_comma_string`, `scopes_cache_key`.

## Parse token responses yourself

```blood
let from_body = neotales.gcp.auth.parse_token_response(
    "{\"access_token\":\"opaque\",\"expires_in\":3600}", 1700000000i64)?
let from_cli = neotales.gcp.auth.parse_gcloud_cli_output("opaque-token-value\n", 1700000000i64)?
```
