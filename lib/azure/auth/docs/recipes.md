# neotales.azure.auth recipes

Namespace `neotales.azure.auth`. Chain and provider token calls need the capabilities in their signatures (the chain `token` form needs `std.sys.Net`, `std.sys.Fs`, `std.sys.Env`, `std.sys.Random`, `std.sys.Process`, `std.sys.Clock`) and fail with `AzureAuthError`. The `_at` forms take an explicit `now_epoch_s` and drop the `Clock` requirement.

## Acquire a token through the standard chain

```blood
pub fn vault_token() -> neotales.azure.auth.AccessToken needs { std.sys.Net, std.sys.Fs, std.sys.Env, std.sys.Random, std.sys.Process, std.sys.Clock } fails { neotales.azure.auth.AzureAuthError } {
    let chain = neotales.azure.auth.DefaultAzureCredential.standard()
    defer neotales.azure.auth.DefaultAzureCredential.close(move chain)
    chain.token("https://vault.azure.net/.default")?
}
```

Standard order: `Environment` then `ManagedIdentity`. The environment credential dispatches internally to workload identity or to the client-secret / client-certificate principals when the matching variables are set, so the standard chain does not list those sources separately.

## Force a refresh, bypassing the cache

```blood
pub fn fresh_token(chain: neotales.azure.auth.DefaultAzureCredential) -> neotales.azure.auth.AccessToken needs { std.sys.Net, std.sys.Fs, std.sys.Env, std.sys.Random, std.sys.Process, std.sys.Clock } fails { neotales.azure.auth.AzureAuthError } {
    chain.token_force_refresh("https://vault.azure.net/.default")?
}
```

`token_at(chain, scope, now)` and `token_force_refresh_at(chain, scope, now)` are the time-injected forms.

## Build a chain over chosen sources

```blood
pub fn secret_only_chain() -> neotales.azure.auth.DefaultAzureCredential {
    let cred = neotales.azure.auth.ClientSecretCredential.new("tenant-id", "client-id", "client-secret-value")
    neotales.azure.auth.DefaultAzureCredential.new([.ClientSecret(cred)])
}
```

`AzureCredentialSource` variants: `Environment`, `WorkloadIdentity`, `ManagedIdentity`, `ClientSecret`, `ClientCertificate`, `AzureCli`, each carrying its provider value.

## Opt in to the Azure CLI explicitly

The CLI is never a default: running a subprocess is a consent decision. Append it with `with_azure_cli`:

```blood
pub fn chain_with_cli() -> neotales.azure.auth.DefaultAzureCredential {
    let chain = neotales.azure.auth.DefaultAzureCredential.standard()
    chain.with_azure_cli(neotales.azure.auth.AzureCliCredential.new())
}
```

Tune the program, tenant, or subscription with `AzureCliCredential.with_program`, `with_tenant`, and `with_subscription`. `command_args(cred, resource)` shows the exact argv without running it.

## Use managed identity directly

```blood
pub fn imds_token() -> neotales.azure.auth.AccessToken needs { std.sys.Net, std.sys.Fs, std.sys.Env, std.sys.Clock } fails { neotales.azure.auth.AzureAuthError } {
    let cred = neotales.azure.auth.ManagedIdentityCredential.new()
    cred.token("https://vault.azure.net/.default")?
}
```

Modes are `ManagedIdentityMode.Imds`, `.AppService`, `.Arc`, and `.Auto` (set with `with_mode`). Builders: `for_app_service(endpoint, header)`, `for_arc(endpoint)`, `with_client_id`, `with_object_id`, `with_resource_id`, `with_imds_endpoint`, `with_identity_endpoint`, `with_identity_header`, `with_arc_challenge_dir`.

## Use the environment credential directly

```blood
pub fn env_token() -> neotales.azure.auth.AccessToken needs { std.sys.Net, std.sys.Fs, std.sys.Env, std.sys.Random, std.sys.Clock } fails { neotales.azure.auth.AzureAuthError } {
    let cred = neotales.azure.auth.EnvironmentCredential.from_process_env()
    cred.token("https://vault.azure.net/.default")?
}
```

`EnvironmentCredential.kind_name(cred)` names the dispatched kind (`ClientSecret`, `ClientCertificate`, `WorkloadIdentity`, or `Missing`).

## Client-certificate credential from a PEM pair

```blood
pub fn cert_chain(tenant: str, client: str, key_pem: str, cert_pem: str) -> neotales.azure.auth.ClientCertificateCredential fails { neotales.azure.auth.AzureAuthError } {
    let input = neotales.azure.auth.ClientCertificatePemInput { tenant_id: tenant, client_id: client, key_pem: key_pem, cert_pem: cert_pem }
    neotales.azure.auth.ClientCertificateCredential.from_pem(input)?
}
```

`from_certificate_path(tenant_id, client_id, certificate_path)` loads from disk paths instead, and `new(tenant_id, client_id, private_key, cert_der)` takes parsed values. `client_assertion_at(cred, now)` builds the JWT client assertion without exchanging it.

## Workload identity from the process environment

```blood
pub fn workload_token() -> neotales.azure.auth.AccessToken needs { std.sys.Net, std.sys.Fs, std.sys.Env, std.sys.Clock } fails { neotales.azure.auth.AzureAuthError } {
    let cred = neotales.azure.auth.WorkloadIdentityCredential.from_process_env()
    cred.token("https://vault.azure.net/.default")?
}
```

Constructed directly: `WorkloadIdentityCredential.new(tenant_id, client_id, token_file)`, optionally `.with_token(token)` (pre-supplied token) or `.with_authority(authority)`. `from_environment(env)` returns `Option` and is `.None` when the federation variables are absent.

## Inspect and invalidate the cache

```blood
pub fn cached(chain: neotales.azure.auth.DefaultAzureCredential) -> Option<neotales.azure.auth.AccessToken> {
    chain.cached_token("https://vault.azure.net/.default")
}

pub fn cached_at(chain: neotales.azure.auth.DefaultAzureCredential, now: i64) -> Option<neotales.azure.auth.AccessToken> {
    chain.cached_fresh_token("https://vault.azure.net/.default", now)
}
```

`chain.invalidate(scope)` drops one scope; `chain.clear_cache()` drops all. Tokens are cached per scope with singleflight refresh (concurrent callers for one scope share one refresh and its outcome) and a default 120-second early-refresh window.

## Parse a token response yourself

```blood
let token = neotales.azure.auth.parse_token_response(
    "{\"access_token\":\"opaque\",\"expires_on\":\"1893456000\"}", 1700000000i64)?
let cli_token = neotales.azure.auth.parse_cli_token_response(
    "{\"accessToken\":\"opaque\",\"expiresOn\":\"2030-01-01T00:00:00Z\"}", 1700000000i64)?
```

## Wipe secret-bearing credentials when done

`ClientSecretCredential.wipe(mut cred)`, `ClientCertificateCredential.wipe(mut cred)`, and `WorkloadIdentityCredential.wipe(mut cred)` clear held secret material. `describe(cred)` on every provider is secret-free.

## Check a token's freshness with a pinned clock

```blood
let token = neotales.azure.auth.AccessToken.new("opaque-token-value", 1893456000i64)
assert token.needs_refresh(1893450000i64, 120i64)
assert !token.is_expired(1700000000i64)
```

`ensure_scope(scope)` substitutes `DEFAULT_SCOPE` for an empty scope, and `scope_to_resource(scope)` strips the `/.default` suffix form. `parse_iso8601_epoch_s(text)` parses ISO 8601 timestamps to epoch seconds (`Option`), with `parse_iso8601_epoch_s_or_fail` as the failing form.
