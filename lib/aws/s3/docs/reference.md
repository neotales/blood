# neotales.aws.s3 reference

Namespace `neotales.aws.s3`, package version 0.0.3. Depends on `neotales.aws.auth` (caps `Clock`, `Env`, `Fs`, `Net`).

## Configuration

`S3Config.new(aws_region, credentials)` for static credentials, or `S3Config.new_with_chain(aws_region, chain)` for chain-resolved credentials (source variant `S3Credentials.Static` / `S3Credentials.Chain`). Builders: `with_endpoint(endpoint)`, `with_force_path_style(on)`, `with_timeout_ms(timeout_ms)` (default `DEFAULT_TIMEOUT_MS` = 30000), `with_credentials(creds)`, `with_credential_chain(chain)`, `with_allow_private_ips(allow)`. Accessors: `effective_endpoint()`, `endpoint_url()`, `is_https()`, `describe(cfg)` (secret-free), `close(move cfg)`.

Endpoint trust is `S3EndpointTrust`: `Strict`, `Custom`, `AllowPrivate`. `with_allow_private_ips(true)` relaxes the private-IP check (`is_forbidden_ip(ip, trust)`); the default refuses non-global endpoint addresses.

Validators: `validate_bucket_name`, `validate_object_key`, `validate_aws_region`, `validate_region`, `validate_endpoint_url`, plus `encode_object_key`, `build_target`, `build_target_from`, `redact_endpoint_url`.

## Client operations

`S3Client.new(move config)`; `close(move client)`; `describe(client)` (secret-free).

| Group | Operations |
| --- | --- |
| Buckets | `create_bucket`, `delete_bucket`, `head_bucket`, `bucket_exists -> bool`, `list_buckets -> Vec<BucketInfo>` |
| Objects | `put_object`, `get_object`, `head_object`, `delete_object`, `delete_objects`, `copy_object`, `list_objects_v2` |
| Multipart | `create_multipart_upload`, `upload_part`, `complete_multipart_upload`, `abort_multipart_upload` |
| Presigned | `presign_get_object`, `presign_put_object`, `presign_head_object`, `presign_delete_object`, `presign_for`, plus an `_at` form of each taking an explicit `amz_date` |
| Credentials | `resolve_credentials() -> AwsCredentials` |
| Escape hatch | `execute_request(method, bucket, key, query, headers, body, not_found_kind) -> HttpResponse` |

Live operations need `std.sys.Net`, `std.sys.Dns`, `std.sys.Fs`, `std.sys.Env`, `std.sys.Clock`. Presign operations need `std.sys.Net`, `std.sys.Fs`, `std.sys.Env`, `std.sys.Clock`.

## Result and option types

- `BucketInfo(name, creation_date)`; `ObjectRef(bucket, key)`; `ObjectSummary(key, last_modified, etag, size, storage_class)`.
- `PutObjectOptions.new()` with `with_content_type`, `with_cache_control`, `with_metadata(key, value)`; `PutObjectResult(etag, version_id: Option<str>)`.
- `GetObjectOptions.new()` with `with_range`, `with_if_match`, `with_if_none_match`; `GetObjectResult(body, content_type, etag, content_length, last_modified, metadata)`.
- `HeadObjectResult(content_type, etag, content_length, last_modified, metadata)`.
- `ListObjectsV2Options.new()` with `with_prefix`, `with_delimiter`, `with_max_keys`, `with_continuation_token`, `with_start_after`; `ListObjectsV2Result(name, contents, common_prefixes, is_truncated, next_continuation_token, key_count)`.
- `CopyObjectResult(etag, last_modified)`; `DeleteObjectsResult(deleted, errors)`; `DeletedObject(key, version_id)`; `DeleteObjectError(key, code, message)`.
- Multipart: `CreateMultipartUploadResult(bucket, key, upload_id)`, `UploadPartResult(etag)` with `with_part_number`, `CompletedPart(part_number, etag)`, `CompleteMultipartUploadResult(location, object, etag)`.

All result types derive `Eq` and have `new` constructors with the field order shown.

## XML helpers

`build_create_bucket_config(region)`, `build_delete_objects(keys)`, `build_complete_multipart_upload(parts)`, `parse_list_buckets`, `parse_list_objects_v2`, `parse_copy_object`, `parse_delete_objects`, `parse_initiate_multipart_upload`, `parse_complete_multipart_upload`, `parse_s3_error -> Option<(code, message)>`, `xml_escape`, `xml_unescape`. Limits: `MAX_XML_BYTES` 33554432, `MAX_XML_DEPTH` 64, `MAX_XML_EVENTS` 100000, `MAX_XML_CHILDREN` 10000; namespace constant `S3_XMLNS`.

## HTTP surface

`HttpRequest` / `HttpResponse` mirror the auth package shapes (`new`, `get`, `head`, `post`, `put`, builders, `describe`, `redacted_headers`). Transport: `tcp_exchange`, `tcp_exchange_configured`. Parsers: `parse_request_s3`, `parse_response_s3`, `parse_response_for_method`, `parse_response_text_s3`, `decode_chunked_s3`, `request_complete_s3`, `require_plain_http_s3`. Limit `MAX_HTTP_RESPONSE_BYTES` = 33554432.

## S3Error variants

`NoSuchBucket`, `NoSuchKey`, `BucketAlreadyExists`, `BucketNotEmpty`, `AccessDenied`, `PreconditionFailed`, `InvalidArgument`, `TlsNotSupported`, `Auth`, `Http { status, code, message }`, `Protocol`, `Io`. Helpers: `describe`, `kind`, `message`, `from_auth(err)`, `map_status_error`, `cap_diagnostic`, `scrub_diagnostic`, `redact_diagnostic`, `redact_texts`, `redact_error_secrets`, `credential_secrets`. Constant `MAX_DIAGNOSTIC_LEN` = 256.

## Supported vs not yet supported

| Supported | Not yet supported |
| --- | --- |
| Bucket create/delete/head/exists/list; object put/get/head/delete (single and batch); copy; ListObjectsV2 with pagination options | TLS transport: default AWS HTTPS endpoints fail with `TlsNotSupported`; live calls need a plain-HTTP endpoint |
| Multipart create/upload-part/complete/abort | Streaming bodies: requests and responses are buffered in memory (`Vec<u8>`) |
| Presigned GET/PUT/HEAD/DELETE URLs and arbitrary-method `presign_for` | Presigned POST forms |
| Static credentials or a `neotales.aws.auth` credential chain | Versioning-aware operations beyond the `version_id` fields returned in results |
| Path-style or virtual-hosted addressing from endpoint and region | Per-request signing overrides beyond `execute_request` |
