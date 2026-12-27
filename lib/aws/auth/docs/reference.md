# neotales.aws.auth reference

Namespace `neotales.aws.auth`, package version 0.0.3. Depends on `neotales.os.env` with the `Env` capability.

## Credential types

- `AwsCredentials`: `new(access_key_id, secret_access_key)`, `from_parts(access_key_id, secret_access_key, session_token, expiration_epoch_s)`, `with_session_token`, `with_expiration`, `has_session_token`, `is_expired(now)`, `needs_refresh(now, window_s)`, `describe` (redacted).
- `CredentialScope`: `new(date_stamp, aws_region, service)`, `text(scope)`.
- Helpers: `now_epoch_s()` (needs `Clock`), `format_amz_timestamps(epoch_s) -> (date_stamp, amz_date)`, `parse_iso8601_epoch_s`, `parse_iso8601_epoch_s_or_fail`.

## Signing

| Function | Notes |
| --- | --- |
| `sign_request(creds, region, service, req, amz_date)` | Header signing with an explicit timestamp. |
| `sign_request_now(creds, region, service, req)` | Same, stamped from the current clock. |
| `presign_url_with(creds, req: PresignRequest)` | Query signing with an explicit timestamp in the request. |
| `presign_url_now(creds, req)` | Same, stamped from the current clock. |
| `SigV4Request.new(method, path)`, `.get(path)`, `.post(path)` | Builders: `with_host`, `with_header`, `with_query_param`, `with_body`, `with_text_body`, `with_content_sha256`, `with_unsigned_payload`. |
| `SignedRequest` | `describe` (redacted), `header(name)`, `redacted_headers`. |
| `signing_key(secret, scope)`, `sigv4_signature(secret, scope, string_to_sign)`, `string_to_sign_for(amz_date, scope, canonical_request)` | Low-level pieces. |
| `canonical_uri`, `canonical_uri_for_service`, `canonical_query_string`, `canonical_header_value`, `canonical_and_signed_headers`, `credential_scope`, `percent_encode`, `sha256_hex`, `hex_lower`, `payload_sha256_of` | Canonicalization helpers. |

Presigned URLs: `expires_s` must be within 1 to 604800 seconds; fragments and reserved `X-Amz-*` parameters in the target URL are rejected.

## Credential sources and providers

`CredentialSource` variants: `Env`, `SharedFiles`, `WebIdentity`, `EcsContainer`, `Imds`.

| Provider | Constructors and builders | `credentials()` needs |
| --- | --- | --- |
| `EnvProvider` | `new()`, `from_environment(env)`, `is_process(p)`, `region(p)` | `Env` |
| `SharedFilesProvider` | `new()`, `from_environment(env)`, `with_profile(p, profile)`, `with_files(creds_file, config_file, profile)`, `resolve_profile(p)`, `region(p)` | `Env`, `Fs` |
| `WebIdentityProvider` | `new(role_arn, token_file)`, `from_process_env()`, `from_environment(env)`, `with_role_session_name`, `with_sts_endpoint`, `with_token`, `with_allow_http_loopback` | `Net`, `Fs`, `Env` |
| `EcsContainerProvider` | `new(full_uri)`, `from_process_env()`, `from_environment(env)`, `with_authorization_token`, `with_authorization_token_file`, `with_allow_http_loopback` | `Net`, `Fs`, `Env` |
| `ImdsProvider` | `new()`, `with_endpoint(endpoint)`, `with_base_endpoint(p, endpoint)`, `with_role(p, role)`, `with_allow_http_loopback` | `Net` |

Standalone helpers: `credentials_from_environment(env)`, `region_from_environment(env)`, `credentials_from_ini_texts`, `region_from_ini_text`, `resolve_shared_profile`, `parse_ini`, `ini_section`, `parse_json_credentials`, `parse_sts_credentials`, `encode_sts_form_body`.

## DefaultAwsCredentialChain

Standard order: `Env` then `SharedFiles` then `WebIdentity` then `EcsContainer` then `Imds` (`DefaultAwsCredentialChain.standard()`). Other constructors: `new(sources)`, `with_refresh_window(sources, refresh_window_s)`, `with_cached_credentials(chain, creds)`. Accessors: `sources`, `describe`, `refresh_window_s`, `cached_credentials`, `cached_fresh_credentials(now)`, `clear_cache`. Resolution: `credentials()` (needs `Net`, `Fs`, `Env`, `Clock`), `credentials_at(now)`, `credentials_force_refresh_at(now)`. Shutdown: `close(move chain)`.

## HTTP surface and limits

`AwsEndpoint.parse(endpoint)`, `address`, `host_header`, `is_https`; `AwsHttpRequest` / `AwsHttpResponse` value types with `describe` and `redacted_headers`; `http_exchange`, `http_exchange_with_limit`, `http_request_url`, `tcp_round_trip`, `tcp_round_trip_limited`, `parse_request`, `parse_response`, `parse_response_text`, `decode_chunked`, `require_plain_http`.

| Constant | Value |
| --- | --- |
| `DEFAULT_IMDS_ENDPOINT` | `http://169.254.169.254` |
| `DEFAULT_ECS_ENDPOINT` | `http://169.254.170.2` |
| `DEFAULT_REFRESH_WINDOW_S` | 120 |
| `MAX_HTTP_RESPONSE_BYTES` | 33554432 |
| `MAX_HTTP_HEAD_BYTES` | 65536 |
| `MAX_HTTP_HEADERS` | 128 |
| `MAX_SHARED_FILE_BYTES` | 1048576 |
| `MAX_TOKEN_FILE_BYTES` | 65536 |
| `MAX_METADATA_RESPONSE_BYTES` | 65536 |
| `MAX_CREDENTIALS_RESPONSE_BYTES` | 1048576 |
| `HTTP_CONNECT_TIMEOUT_MS` / `HTTP_IO_TIMEOUT_MS` | 3000 / 20000 |

## AwsAuthError variants

`MissingCredentials`, `InvalidConfig`, `Http`, `Protocol`, `Io`, `Signing`, `UnsupportedTls` (each carries a secret-free `message`). Helpers: `describe`, `kind`, `message`, plus `redact_secret(text, secret)`.

## Supported vs not yet supported

| Supported | Not yet supported |
| --- | --- |
| SigV4 header signing and presigned URLs for any AWS service/region pair | TLS transport: `https://` endpoints fail with `UnsupportedTls`; nothing silently falls back to plaintext |
| Env, shared files (INI), web identity (STS), ECS container credentials, IMDS | SSO and credential-process flows: no provider exists for them |
| Plain HTTP only for IMDS/ECS link-local endpoints, or literal loopback via `with_allow_http_loopback()` | Plain HTTP to arbitrary hosts: rejected |
| Chain caching with a 120s default refresh window and singleflight refresh | Persisting refreshed credentials to shared files |
| Redacted `describe` output on credentials, requests, and errors | Streaming request/response bodies: bodies are buffered (`Vec<u8>`) |
