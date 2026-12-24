# neotales.aws.s3

A small, dependency-light S3 client for Blood: buckets and objects, multipart upload, copy, batch delete, and presigned URLs — signed with SigV4 from `neotales.aws.auth` and speaking plain HTTP/1.1 over TCP.

## TLS limitation (read first)

**`https://` endpoints fail closed with `S3Error.TlsNotSupported`.** Blood 0.0.19 has no TLS transport (`tls.io`) yet, and silently downgrading an AWS-signed request to plaintext HTTP would put the `Authorization` header and any session token on the wire in the clear. So:

- Real AWS endpoints (`https://s3.<region>.amazonaws.com`) cannot be used for live requests today. They work for config/path/presign construction only — presigned URLs for `https://` hosts are produced correctly, but this client will not execute them itself.
- Localstack-style emulators (Floci, MinIO) over `http://127.0.0.1:<port>` or a DNS hostname (`http://localhost:<port>`, `http://minio:9000` — resolved via `std.sys.Dns`) with `force_path_style = true` work fully, including the live test suite.

When Blood ships TLS, the fix is inside `http.blood` (`tcp_exchange`): the `TlsNotSupported` guard is the only thing standing between this client and HTTPS endpoints.

## Architecture

| File | Role |
| --- | --- |
| `src/error.blood` | `S3Error` enum + `describe`/`kind`/`message`, HTTP-status → variant mapping, secret redaction helpers. Messages never carry credential material. |
| `src/config.blood` | `S3Config` (region, endpoint, addressing style, credential source, timeout, SSRF policy), `S3Credentials` (static vs default chain), region/endpoint validation (userinfo/query/fragment rejected; `describe()` redacts them), bucket/key validation (per-label rules, AWS-reserved prefixes/suffixes, control-byte rejection in keys), and request-target (URL/Host) construction for virtual-hosted and path-style addressing (IP-literal endpoints and dotted buckets fall back to path style; IPv6 hosts are bracketed in virtual-host headers). |
| `src/types.blood` | Typed request/response structs (`BucketInfo`, `ObjectSummary`, `ListObjectsV2Options/Result`, `PutObjectOptions/Result`, `GetObjectOptions/Result`, `HeadObjectResult`, `CopyObjectResult`, multipart and batch-delete types, plus `ObjectRef` (grouped bucket/key for `copy_object`)). ETags are always returned with surrounding quotes stripped; `GetObjectOptions.with_if_match`/`with_if_none_match` re-quote bare etags for the wire. |
| `src/xml.blood` | Sans-I/O S3 XML codec (single bounded pass: `MAX_XML_BYTES`/`MAX_XML_DEPTH`/`MAX_XML_EVENTS`/`MAX_XML_CHILDREN` caps, comments/PIs skipped, CDATA treated as text, `<!DOCTYPE` rejected, unclosed/mismatched tags and surrogate or XML-illegal character references fail `Protocol`, element text preserved exactly — never trimmed): parses `ListAllMyBucketsResult`, `ListBucketResult`, `InitiateMultipartUploadResult`, `CompleteMultipartUploadResult`, `CopyObjectResult`, `DeleteResult`, and `<Error>` documents; builds `CreateBucketConfiguration`, `Delete`, and `CompleteMultipartUpload` request bodies with proper escaping. |
| `src/http.blood` | Plain HTTP/1.1 transport over `std.sys.Net` with `std.sys.Dns` resolution, a bounded connect/send/read deadline (`timeout_ms`; reads also stop once a complete response arrives instead of waiting for EOF), and an SSRF guard on resolved addresses (`S3EndpointTrust`). Binary-safe bodies (`Vec<u8>` end to end, never decoded as UTF-8), strict `Content-Length`/`chunked` framing (all `Transfer-Encoding` headers checked, CRLF terminators required, status bounded to 100–599, interim 1xx skipped), `Connection: close`, and the HEAD/204/304 zero-body rule (a `HEAD` response advertising `Content-Length: 12345` yields empty body bytes, never a truncated-body error). Outbound requests are validated (RFC 9110 header names, no control bytes, no caller `Transfer-Encoding` beside the emitted `Content-Length`). Request/response `describe()` and `redacted_headers()` never expose `Authorization` or `X-Amz-Security-Token`. |
| `src/client.blood` | `S3Client`: every operation signs via `neotales.aws.auth` (`sign_request_now`, service `s3`, `x-amz-content-sha256` included), resolves credentials per request (static, or the default credential chain), and maps status + `<Error><Code>` onto `S3Error` (`NoSuchKey`, `BucketNotEmpty`, `AccessDenied`, …), redacting server text of the request's own secrets — including HTTP-200 embedded `<Error>` (`CopyObject`, `CompleteMultipartUpload`, …) and per-object `DeleteObjects` errors, whose diagnostic text is marker-scrubbed (`Authorization:`, `Signature=`, …) and capped at 256 bytes. Enforces S3 protocol limits locally (≤1000 keys in `delete_objects`; part numbers `1..=10000`, ≤10000 parts, no duplicates). Presigned URLs are built via `auth.presign_url` with the raw-path/encoded-wire-path reconciliation documented there (expiry `1..=604800`, method allowlist, `?`/`#` keys rejected). |

Credential handling reuses `neotales.aws.auth` wholesale: `AwsCredentials`, `DefaultAwsCredentialChain` (env → shared files → web identity → ECS → IMDS), and all SigV4 signing. Nothing about signing is duplicated here.

Two ownership notes shaped by the linear chain handle:

- A `S3Config` holding a credential chain is **linear** (the chain's cache mutex cannot be copied), so configs and clients are consumed, not cloned. End them with `defer S3Client.close(move client)` (or `S3Config.close(move cfg)` for a bare config) — replacing a chain via `with_credentials`/`with_credential_chain` releases the old chain for you.
- `timeout_ms` (default 30000; `0` means the default, never unbounded) bounds the whole exchange: connect uses it as the socket timeout and send/read run non-blocking against the same deadline, stopping early once a complete response arrives. Bodies are likewise fully buffered in memory (`Vec<u8>` in both directions) — there is no streaming upload/download, so very large objects cost their full size in RAM.
- SSRF guard: endpoint addresses are classified after DNS resolution (`S3EndpointTrust`). Link-local addresses (including the cloud metadata address `169.254.169.254` and `fe80::/10`) are always refused, as are unspecified/multicast/documentation addresses; loopback/RFC1918 addresses are refused for the default AWS host but allowed for an explicitly configured custom endpoint (local emulators). `with_allow_private_ips(true)` disables the guard — only for fully trusted endpoints.

## Quick start

```blood
namespace myapp

// Static credentials against a local Floci/MinIO emulator:
let creds = neotales.aws.auth.AwsCredentials.new("test", "test")
let cfg = neotales.aws.s3.S3Config.new("us-east-1", creds)
    .with_endpoint("http://127.0.0.1:4566")
    .with_force_path_style(true)
let client = neotales.aws.s3.S3Client.new(move cfg)
defer neotales.aws.s3.S3Client.close(move client)

client.create_bucket("photos")?

let body: Vec<u8> = [0u8, 255u8, 10u8, 65u8]   // binary-safe
let put = client.put_object("photos", "dir/hello.bin", body,
    neotales.aws.s3.PutObjectOptions.new()
        .with_content_type("application/octet-stream")
        .with_metadata("Author", "tester"))?

let got = client.get_object("photos", "dir/hello.bin", neotales.aws.s3.GetObjectOptions.new())?
// got.body == [0, 255, 10, 65]; got.etag has no surrounding quotes;
// got.metadata == [("author", "tester")]

let page = client.list_objects_v2("photos",
    neotales.aws.s3.ListObjectsV2Options.new().with_prefix("dir/").with_delimiter("/"))?
```

Default-chain credentials (real AWS-shaped flows, once TLS exists):

```blood
let chain = neotales.aws.auth.DefaultAwsCredentialChain.standard()
let cfg = neotales.aws.s3.S3Config.new_with_chain("eu-west-1", move chain)
    // endpoint defaults to https://s3.eu-west-1.amazonaws.com (TlsNotSupported today)
let client = neotales.aws.s3.S3Client.new(move cfg)
```

### Operations

- Buckets: `create_bucket` (empty body for `us-east-1`, `CreateBucketConfiguration` otherwise), `delete_bucket`, `head_bucket` (fails `NoSuchBucket` on 404), `bucket_exists` (boolean convenience), `list_buckets`.
- Objects: `put_object` (Content-Type / Cache-Control / `x-amz-meta-*`; metadata keys validated as header tokens, duplicates rejected), `get_object` (`Range`, `If-Match`, `If-None-Match` — bare etags are re-quoted; metadata extracted from `x-amz-meta-*` headers), `head_object`, `delete_object`, `delete_objects` (batch, with `Content-MD5`, ≤1000 keys, per-object errors redacted), `copy_object(ObjectRef, ObjectRef)` (grouped source/destination, so bucket/key cannot transpose; HTTP-200 embedded `<Error>` handled), `list_objects_v2` (prefix/delimiter/max-keys clamped to 1..=1000/continuation-token/start-after).
- Multipart: `create_multipart_upload` → `upload_part` (result carries `part_number`) → `complete_multipart_upload` (parts sorted by number in the XML; part numbers `1..=10000`, ≤10000 parts, duplicates rejected locally) / `abort_multipart_upload`. Note real S3 (and Floci) require ≥ 5 MiB for every part except the last.
- Presigned URLs: `presign_get_object`, `presign_head_object`, `presign_put_object`, `presign_delete_object`, plus deterministic `*_at(..., amz_date)` forms for tests. Expiry must be `1..=604800` seconds. Keys with spaces and other special characters produce correctly percent-encoded final URLs whose signatures match the encoded path actually sent — except keys containing `?` or `#`, which are rejected here (their raw form would corrupt the signed URL; use direct requests for those).

Error mapping follows the S3 `<Code>` first (`NoSuchBucket`, `NoSuchKey`, `BucketAlreadyExists`/`BucketAlreadyOwnedByYou`, `BucketNotEmpty`, `AccessDenied`/`SignatureDoesNotMatch`/`InvalidAccessKeyId`, `PreconditionFailed`, `InvalidArgument`/`InvalidBucketName`), then bare statuses (404 → key vs bucket by operation, 403 → `AccessDenied`, 412/304 → `PreconditionFailed`), else `S3Error.Http { status, code, message }`.

## Tests

```bash
blood test lib/aws/s3    # unit + loopback-mock tests, plus live Floci tests when Docker is available
blood check              # whole-workspace type check (finish gate)
blood lint lib/aws/s3
```

- `src/s3_tests.blood` — config/redaction (marker scrubbing + diagnostic caps), region/endpoint validation and describe redaction, bucket & key validation (labels, reserved names, control bytes), virtual-hosted vs path-style targeting (ports, base paths, special characters, IPv6/dotted fallbacks), the XML codec (comment/CDATA/PI skipping, DOCTYPE/unclosed rejection, text preservation, numeric strictness, depth/children caps), HTTP framing (HEAD zero-body, strict chunked, status bounds, interim 1xx, binary, outbound validation), the SSRF classification, HTTPS fail-closed, presigned URLs (expiry/method/`?`-key validation), multipart/batch-delete protocol limits, error mapping, MD5/ETag vectors, and loopback mock TCP servers driving the real client end to end — including embedded-`<Error>` redaction and a `localhost` hostname endpoint.
- `src/s3_live_tests.blood` — gated on `neotales.test_containers_lite.is_available()`; starts `floci/floci:latest` (port 4566) via `test_containers_lite` and exercises bucket/object lifecycle, binary bodies + metadata, byte ranges, copy, delimited/paginated listing (delimiter grouping asserted strictly), batch delete, a presigned PUT→GET round trip, and multipart upload/abort against the real emulator. Hosts without Docker skip these cleanly.
