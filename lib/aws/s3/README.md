# neotales.aws.s3

A small, dependency-light S3 client for Blood: buckets and objects, multipart upload, copy, batch delete, and presigned URLs — signed with SigV4 from `neotales.aws.auth` and speaking plain HTTP/1.1 over TCP.

## TLS limitation (read first)

**`https://` endpoints fail closed with `S3Error.TlsNotSupported`.** Blood 0.0.19 has no TLS transport (`tls.io`) yet, and silently downgrading an AWS-signed request to plaintext HTTP would put the `Authorization` header and any session token on the wire in the clear. So:

- Real AWS endpoints (`https://s3.<region>.amazonaws.com`) cannot be used for live requests today. They work for config/path/presign construction only — presigned URLs for `https://` hosts are produced correctly, but this client will not execute them itself.
- Localstack-style emulators (Floci, MinIO) over `http://127.0.0.1:<port>` with `force_path_style = true` work fully, including the live test suite.

When Blood ships TLS, the fix is inside `http.blood` (`tcp_exchange`): the `TlsNotSupported` guard is the only thing standing between this client and HTTPS endpoints.

## Architecture

| File | Role |
| --- | --- |
| `src/error.blood` | `S3Error` enum + `describe`/`kind`/`message`, HTTP-status → variant mapping, secret redaction helpers. Messages never carry credential material. |
| `src/config.blood` | `S3Config` (region, endpoint, addressing style, credential source, timeout), `S3Credentials` (static vs default chain), bucket/key validation, and request-target (URL/Host) construction for virtual-hosted and path-style addressing. |
| `src/types.blood` | Typed request/response structs (`BucketInfo`, `ObjectSummary`, `ListObjectsV2Options/Result`, `PutObjectOptions/Result`, `GetObjectOptions/Result`, `HeadObjectResult`, `CopyObjectResult`, multipart and batch-delete types). ETags are always returned with surrounding quotes stripped. |
| `src/xml.blood` | Sans-I/O S3 XML codec: parses `ListAllMyBucketsResult`, `ListBucketResult`, `InitiateMultipartUploadResult`, `CompleteMultipartUploadResult`, `CopyObjectResult`, `DeleteResult`, and `<Error>` documents (tolerating XML declarations, default/prefixed namespaces, attributes, self-closing tags, and entity/numeric character references); builds `CreateBucketConfiguration`, `Delete`, and `CompleteMultipartUpload` request bodies with proper escaping. |
| `src/http.blood` | Plain HTTP/1.1 transport over `std.sys.Net`: binary-safe bodies (`Vec<u8>` end to end, never decoded as UTF-8), `Content-Length` and `chunked` framing, `Connection: close`, and the HEAD/204/304 zero-body rule (a `HEAD` response advertising `Content-Length: 12345` yields empty body bytes, never a truncated-body error). Request/response `describe()` and `redacted_headers()` never expose `Authorization` or `X-Amz-Security-Token`. |
| `src/client.blood` | `S3Client`: every operation signs via `neotales.aws.auth` (`sign_request_now`, service `s3`, `x-amz-content-sha256` included), resolves credentials per request (static, or the default credential chain), and maps status + `<Error><Code>` onto `S3Error` (`NoSuchKey`, `BucketNotEmpty`, `AccessDenied`, …), redacting server text of the request's own secrets. Presigned URLs are built via `auth.presign_url` with the raw-path/encoded-wire-path reconciliation documented there. |

Credential handling reuses `neotales.aws.auth` wholesale: `AwsCredentials`, `DefaultAwsCredentialChain` (env → shared files → web identity → ECS → IMDS), and all SigV4 signing. Nothing about signing is duplicated here.

Two ownership notes shaped by the linear chain handle:

- A `S3Config` holding a credential chain is **linear** (the chain's cache mutex cannot be copied), so configs and clients are consumed, not cloned. End them with `defer S3Client.close(move client)` (or `S3Config.close(move cfg)` for a bare config) — replacing a chain via `with_credentials`/`with_credential_chain` releases the old chain for you.
- `timeout_ms` is stored on the config (default 30000) for callers; the current TCP transport connects without a deadline and relies on socket EOF. Bodies are likewise fully buffered in memory (`Vec<u8>` in both directions) — there is no streaming upload/download, so very large objects cost their full size in RAM.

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
- Objects: `put_object` (Content-Type / Cache-Control / `x-amz-meta-*`), `get_object` (`Range`, `If-Match`, `If-None-Match`; metadata extracted from `x-amz-meta-*` headers), `head_object`, `delete_object`, `delete_objects` (batch, with `Content-MD5`), `copy_object`, `list_objects_v2` (prefix/delimiter/max-keys/continuation-token/start-after).
- Multipart: `create_multipart_upload` → `upload_part` → `complete_multipart_upload` (parts sorted by number in the XML) / `abort_multipart_upload`. Note real S3 (and Floci) require ≥ 5 MiB for every part except the last.
- Presigned URLs: `presign_get_object`, `presign_put_object`, `presign_delete_object`, plus deterministic `*_at(..., amz_date)` forms for tests. Keys with spaces and other special characters produce correctly percent-encoded final URLs whose signatures match the encoded path actually sent.

Error mapping follows the S3 `<Code>` first (`NoSuchBucket`, `NoSuchKey`, `BucketAlreadyExists`/`BucketAlreadyOwnedByYou`, `BucketNotEmpty`, `AccessDenied`/`SignatureDoesNotMatch`/`InvalidAccessKeyId`, `PreconditionFailed`, `InvalidArgument`/`InvalidBucketName`), then bare statuses (404 → key vs bucket by operation, 403 → `AccessDenied`, 412/304 → `PreconditionFailed`), else `S3Error.Http { status, code, message }`.

## Tests

```bash
blood test lib/aws/s3    # unit + loopback-mock tests, plus live Floci tests when Docker is available
blood check              # whole-workspace type check (finish gate)
blood lint lib/aws/s3
```

- `src/s3_tests.blood` — config/redaction, bucket & key validation, virtual-hosted vs path-style targeting (ports, base paths, special characters), the XML codec, HTTP framing (HEAD zero-body, chunked, binary), HTTPS fail-closed, presigned URLs, error mapping, MD5/ETag vectors, and a loopback mock TCP server driving the real client end to end.
- `src/s3_live_tests.blood` — gated on `neotales.test_containers_lite.is_available()`; starts `floci/floci:latest` (port 4566) via `test_containers_lite` and exercises bucket/object lifecycle, binary bodies + metadata, byte ranges, copy, delimited/paginated listing, batch delete, a presigned PUT→GET round trip, and multipart upload/abort against the real emulator. Hosts without Docker skip these cleanly.
