# neotales.azure.auth reference

Namespace `neotales.azure.auth`, package version 0.0.3. Depends on `neotales.crypto` (cap `Random`), `neotales.os.env` (cap `Env`), and `neotales.exec`.

## Credential sources

`AzureCredentialSource` variants, in chain order: `Environment(EnvironmentCredential)`, `WorkloadIdentity(WorkloadIdentityCredential)`, `ManagedIdentity(ManagedIdentityCredential)`, `ClientSecret(ClientSecretCredential)`, `ClientCertificate(ClientCertificateCredential)`, `AzureCli(AzureCliCredential)`.

The standard chain (`DefaultAzureCredential.standard()`) is exactly `Environment` then `ManagedIdentity`. The environment credential already dispatches to workload identity and to the client-secret / client-certificate principals when their variables are set. The Azure CLI source appears only when added with `with_azure_cli(chain, cred)`.

## Providers

| Provider | Constructors | Token forms |
| --- | --- | --- |
| `EnvironmentCredential` | `new()`, `from_process_env()`, `from_environment(env)`; `kind_name(cred)` | `token(scope)`, `token_at(scope, now)` |
| `WorkloadIdentityCredential` | `new(tenant_id, client_id, token_file)`, `from_process_env()`, `from_environment(env) -> Option`, `with_authority`, `with_token`, `wipe` | `token(scope)`, `token_at(scope, now)` |
| `ManagedIdentityCredential` | `new()`, `from_process_env()`, `for_app_service(endpoint, header)`, `for_arc(endpoint)`, `with_mode`, `with_client_id`, `with_object_id`, `with_resource_id`, `with_imds_endpoint`, `with_identity_endpoint`, `with_identity_header`, `with_arc_challenge_dir`; `mode_name(cred)` | `token(scope)`, `token_at(scope, now)` |
| `ClientSecretCredential` | `new(tenant_id, client_id, client_secret)`, `with_authority`, `wipe`; `tenant_id(cred)`, `client_id(cred)`, `endpoint(cred)` | `token(scope)`, `token_at(scope, now)` |
| `ClientCertificateCredential` | `new(tenant_id, client_id, private_key, cert_der)`, `from_certificate_path(...)`, `from_pem(input)`, `with_authority`, `wipe`; `endpoint(cred)`, `client_assertion_at(cred, now)` | `token(scope)`, `token_at(scope, now)` |
| `AzureCliCredential` | `new()`, `with_program`, `with_tenant`, `with_subscription`, `with_mock_output`, `with_mock_runner`; `command_args(cred, resource)` | `token(scope)`, `token_at(scope, now)` |

`ManagedIdentityMode`: `Imds`, `AppService`, `Arc`, `Auto`. `EnvironmentCredentialKind`: `ClientSecret`, `ClientCertificate`, `WorkloadIdentity`, `Missing`.

## DefaultAzureCredential

Constructors: `new(sources)`, `with_refresh_window(sources, refresh_window_s)`, `standard()`. Builders: `with_azure_cli(move chain, cred)`. Accessors: `sources(chain)`, `describe(chain)`, `refresh_window_s(chain)`, `cached_token(chain, scope)`, `cached_fresh_token(chain, scope, now)`, `invalidate(chain, scope)`, `clear_cache(chain)`. Resolution: `token(chain, scope)`, `token_at(chain, scope, now)`, `token_force_refresh(chain, scope)`, `token_force_refresh_at(chain, scope, now)`. Shutdown: `close(move chain)`.

## AccessToken and TokenCache

`AccessToken.new(token, expires_on_epoch_s)`, field `token`, methods `describe` (secret-free), `is_expired(tok, now)`, `needs_refresh(tok, now, window_s)`. `DEFAULT_SCOPE` = `https://vault.azure.net/.default`.

`TokenCache`: `new()`, `with_refresh_window(refresh_window_s)`; `get`, `lookup(cache, scope, now)`, `store`, `invalidate`, `clear`, `is_fresh(cache, scope, now)`, `refresh_window_s`, `describe` (secret-free), `close(move cache)`. Singleflight: `try_claim_refresh(cache, scope, now, ignore_fresh) -> (generation, ...)`, `finish_refresh_success`, `finish_refresh_failure`, `refresh_snapshot`. Limits: `MAX_TOKEN_CACHE_ENTRIES` = 1024, `DEFAULT_REFRESH_WINDOW_S` = 120.

## Helpers

- URLs and scopes: `token_endpoint(authority, tenant_id)`, `normalize_authority`, `ensure_scope`, `scope_to_resource`, `now_epoch_s()` (needs `Clock`), `parse_iso8601_epoch_s`, `parse_iso8601_epoch_s_or_fail`.
- Responses: `parse_token_response(body, now)`, `parse_cli_token_response(body, now)`.
- Managed identity URLs: `managed_identity_imds_url`, `managed_identity_app_service_url`, `managed_identity_arc_url`, `arc_challenge_path`, `validate_arc_challenge_path`.
- Encoding: `percent_encode`, `form_encode(pairs)`.
- Environment dispatch: `environment_credential_kind_from_env(env)`.
- CLI hardening: `is_valid_cli_program(program)`, `is_valid_cli_option_value(value)`.
- JWT (certificate credentials): `build_client_assertion`, `build_rs256_jwt`, `jwt_header_json`, `jwt_claims_json`, `cert_x5t`, `cert_x5t_s256`, `cert_x5t_from_pem`, `cert_x5t_s256_from_pem`, `certificate_der_from_pem`, `pem_blocks`, `pem_block_der`, `rsa_private_key_from_pem`, `rsa_private_key_from_der`, `base64_encode`, `base64_decode`, `base64url_encode`, `base64url_decode`, `base64url_encode_text`, `verify_rs256_jwt`, `json_escape`.
- HTTP: `AzureEndpoint.parse`, `AzureHttpRequest`, `AzureHttpResponse`, `http_exchange`, `http_exchange_with_policy`, `http_request_url`, `http_request_url_with_policy`, `tcp_round_trip`, `parse_request`, `parse_response`, `decode_chunked`, `require_plain_http`, `validate_plain_http_endpoint`, `is_loopback_literal_host`. `PlainHttpPolicy` variants: `LiteralLoopbackOnly`, `ImdsOrLiteralLoopback`, `LoopbackOrLocalhost`, `LoopbackLocalhostOrImds`.

## Constants

`DEFAULT_AUTHORITY` = `https://login.microsoftonline.com`; `DEFAULT_IMDS_ENDPOINT` = `http://169.254.169.254`; `IMDS_TOKEN_PATH` = `/metadata/identity/oauth2/token`; `CLIENT_ASSERTION_TYPE` = `urn:ietf:params:oauth:client-assertion-type:jwt-bearer`; `DEFAULT_ARC_CHALLENGE_DIR` = `/var/opt/azcmagent/tokens`; limits `MAX_HTTP_RESPONSE_BYTES` and `MAX_TOKEN_RESPONSE_BYTES` = 1048576, `MAX_HTTP_HEAD_BYTES` = 65536, `MAX_HTTP_HEADERS` = 128, connect/IO timeouts 2000/20000 ms.

## AzureAuthError variants

`MissingCredentials`, `InvalidConfig`, `Http`, `Protocol`, `Io`, `Signing`, `Cli`, `UnsupportedTls` (each with a secret-free `message`). Helpers: `describe`, `kind`, `message`, `is_missing_credentials`, `is_retryable`, `redact_secret(text, secret)`.

## Supported vs not yet supported

| Supported | Not yet supported |
| --- | --- |
| Environment (secret, certificate, workload-identity dispatch), managed identity (IMDS, App Service, Arc, Auto), client secret, client certificate, workload identity, opt-in Azure CLI | TLS transport: `https://` endpoints fail with `UnsupportedTls`; live calls are limited to permitted loopback endpoints and link-local IMDS |
| Per-scope token caching with singleflight refresh and a 120s default refresh window | Interactive/browser sign-in flows: no device-code or authorization-code provider |
| RS256 client assertions with x5t and x5t#S256 thumbprints | Other JWT algorithms (for example ECDSA keys) |
| Managed identity for system- and user-assigned identities (client id, object id, resource id) | Azure CLI in the standard chain: it is opt-in only, via `with_azure_cli` |
| Secret-free `describe` output and `wipe` for secret-bearing credentials | Streaming HTTP bodies: request and response bodies are buffered |
