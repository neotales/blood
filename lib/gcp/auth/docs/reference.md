# neotales.gcp.auth reference

Namespace `neotales.gcp.auth`, package version 0.0.3. Depends on `neotales.crypto` (cap `Random`), `neotales.os.env` (cap `Env`), and `neotales.exec`.

## Credential sources and the standard chain

`GcpCredentialSource` variants: `FromEnvironmentVariable`, `FromWellKnownFile`, `FromFile(str)`, `ServiceAccount(ServiceAccountCredential)`, `AuthorizedUser(AuthorizedUserCredential)`, `MetadataServer(MetadataServerCredential)`, `GcloudCli(GcloudCliCredential)`.

The standard chain (`DefaultGcpCredentialChain.standard()`) is `FromEnvironmentVariable`, then `FromWellKnownFile`, then `MetadataServer`, then `GcloudCli`. Both file sources auto-detect the credential type. An explicitly configured file that fails to load does not fall through silently.

Path helpers: `google_application_credentials_path_from_env(env)`, `google_application_credentials_path_from_process_env()`, `well_known_adc_path(cloudsdk_config, home, appdata)`, `well_known_adc_path_from_env(env)`, `well_known_adc_path_from_process_env()`.

## Providers

| Provider | Constructors | Token forms |
| --- | --- | --- |
| `ServiceAccountCredential` | `new(config)`, `from_json(text)`, `from_file(path)`, `from_rsa_key(client_email, private_key, private_key_id, token_uri)`; builders `with_subject`, `with_impersonated_subject`, `with_project_id`, `with_token_uri`; `wipe` | `token(scopes)`, `token_at(scopes, now)`, `token_for_scope_at(scope, now)`; assertions `jwt_bearer_assertion(scopes)`, `jwt_bearer_assertion_at(scopes, now)`, `build_self_signed_jwt_at(audience, now)`, `self_signed_jwt(audience, now)` |
| `AuthorizedUserCredential` | `new(client_id, client_secret, refresh_token)`, `from_json(text)`, `from_file(path)`; builders `with_quota_project_id`, `with_token_uri`; `wipe` | `token(scopes)`, `token_at(scopes, now)`, `token_for_scope_at(scope, now)` |
| `MetadataServerCredential` | `new()`, `from_process_env()`; builders `with_account`, `with_service_account`, `with_host`, `with_endpoint` | `token(scopes)`, `token_at(scopes, now)`, `token_for_scope_at(scope, now)`; URL builders `metadata_url(scopes)`, `token_url(scopes)` |
| `GcloudCliCredential` | `new()`, `for_print_access_token()`, `for_application_default()`; builders `with_program`, `with_adc`, `with_application_default`, `with_print_access_token`, `with_mock_output`, `with_mock_runner`; `command_args(cred)` | `token(scopes)`, `token_at(scopes, now)` |

Accessors on service-account credentials: `client_email`, `private_key_id`, `project_id`, `impersonated_subject`, `token_uri`, `describe` (secret-free). On authorized-user credentials: `client_id`, `quota_project_id`, `token_uri`, `describe`. On metadata credentials: `account`, `host`, `describe`.

Detection: `DetectedCredential` (`ServiceAccount`, `AuthorizedUser`) with `describe` and `token_at`; `detect_credential_from_json(text)`, `credential_from_json_file(path)`, `credential_kind_from_json_text(text) -> str`.

## DefaultGcpCredentialChain

Constructors: `new(sources)`, `with_refresh_window(sources, refresh_window_s)`, `standard()`. Accessors: `sources(chain)`, `describe(chain)` (secret-free), `refresh_window_s(chain)`, `cached_token(chain, scopes)`, `cached_token_for_scope(chain, scope)`, `cached_fresh_token(chain, scopes, now)`, `invalidate(chain, scopes)`, `invalidate_scope(chain, scope)`, `clear_cache(chain)`. Resolution: `token(chain, scopes)`, `token_for_scope(chain, scope)`, `token_at(chain, scopes, now)`, `token_for_scope_at(chain, scope, now)`, `token_force_refresh_at(chain, scopes, now)`. Shutdown: `close(move chain)`.

## GcpAccessToken and TokenCache

`GcpAccessToken.new(token, expires_on_epoch_s)`, `new_with_type(token, expires_on_epoch_s, token_type)`, field `token`; methods `describe` (secret-free), `is_expired(tok, now)`, `needs_refresh(tok, now, window_s)`, `token_type_name(tok)`, `with_quota_project_id`. `DEFAULT_SCOPE` = `https://www.googleapis.com/auth/cloud-platform`.

`TokenCache`: `new()`, `with_refresh_window(refresh_window_s)`; `get(cache, scope)`, `lookup(cache, scope, now)`, `store`, `invalidate`, `clear`, `is_fresh(cache, scope, now)`, `refresh_window_s`, `describe` (secret-free), `close(move cache)`. Limits: `MAX_TOKEN_CACHE_ENTRIES` = 1024, `DEFAULT_REFRESH_WINDOW_S` = 120.

Scope helpers: `normalize_scopes`, `parse_scopes`, `scopes_to_string`, `scopes_to_comma_string`, `scopes_cache_key`, `now_epoch_s()` (needs `Clock`), `add_epoch_saturating`.

## JWT helpers

`build_jwt_bearer_assertion(key, input)`, `build_oauth2_jwt_bearer_assertion(key, input)`, `build_self_signed_jwt(key, input)`, `sign_rs256_jwt(key, header_json, claims_json)`, `verify_rs256_jwt(public_key, jwt)`, `gcp_jwt_header_json(kid)`, `jwt_bearer_claims_json(claims)`, `self_signed_claims_json(iss, sub, aud, iat, exp)`, `json_escape`. Key parsing: `rsa_private_key_from_pem`, `rsa_private_key_from_der`, `pem_blocks`, `pem_block_der`. Encoding: `base64_encode`, `base64_decode`, `base64url_encode`, `base64url_decode`, `base64url_encode_text`.

Response parsing: `parse_token_response(body, now)`, `parse_gcloud_cli_output(text, now)`, `form_encode(pairs)`, `percent_encode`.

## HTTP surface and constants

`GcpEndpoint.parse`, `GcpHttpRequest`, `GcpHttpResponse`, `http_exchange`, `http_exchange_with_policy`, `http_request_url`, `tcp_round_trip`, `parse_request`, `parse_response`, `parse_response_text`, `decode_chunked`, `require_plain_http`, `validate_plain_http_endpoint`, `is_header_name`, `is_metadata_host`, `is_loopback_literal_host`, `mapped_dial_host`. `PlainHttpPolicy` variants: `LiteralLoopbackOnly`, `MetadataOrLiteralLoopback`, `LoopbackOrLocalhost`, `LoopbackLocalhostOrMetadata`.

| Constant | Value |
| --- | --- |
| `DEFAULT_METADATA_HOST` | `metadata.google.internal` |
| `DEFAULT_METADATA_ENDPOINT` | `http://metadata.google.internal` |
| `DEFAULT_METADATA_ACCOUNT` | `default` |
| `METADATA_SERVER_IP` | `169.254.169.254` |
| `DEFAULT_TOKEN_URI` | `https://oauth2.googleapis.com/token` |
| `JWT_BEARER_GRANT_TYPE` | `urn:ietf:params:oauth:grant-type:jwt-bearer` |
| `MAX_HTTP_RESPONSE_BYTES`, `MAX_TOKEN_RESPONSE_BYTES` | 1048576 |
| `MAX_HTTP_HEAD_BYTES`, `MAX_HTTP_HEADERS` | 65536, 128 |
| `HTTP_CONNECT_TIMEOUT_MS`, `HTTP_IO_TIMEOUT_MS` | 2000, 20000 |

## GcpAuthError variants

`MissingCredentials`, `InvalidConfig`, `Http`, `Protocol`, `Io`, `Signing`, `Cli`, `UnsupportedTls` (each with a secret-free `message`). Helpers: `describe`, `kind`, `message`, `is_missing_credentials`, `is_retryable`, `redact_secret(text, secret)`.

## Supported vs not yet supported

| Supported | Not yet supported |
| --- | --- |
| ADC chain: environment-variable file, well-known file, explicit file, service account, authorized user, metadata server, `gcloud` CLI | TLS transport: HTTPS token endpoints fail with `UnsupportedTls` |
| Service-account JWT-bearer exchange and self-signed JWTs (RS256) | Workload Identity Federation: no source exists for external identity pools in `GcpCredentialSource` |
| Per-scope-set token caching with a 120s default refresh window | IAM impersonation token exchange (`generateAccessToken`): not implemented; `with_impersonated_subject` only sets the JWT `sub` claim |
| Metadata-server tokens over plain HTTP to the metadata address | API-key authentication: no such credential type is exported |
| Secret-free `describe` output and `wipe` for secret-bearing credentials | Streaming HTTP bodies: request and response bodies are buffered |
