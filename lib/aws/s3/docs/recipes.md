# neotales.aws.s3 recipes

Namespace `neotales.aws.s3`, signing delegated to `neotales.aws.auth`. Client operations need `std.sys.Net`, `std.sys.Dns`, `std.sys.Fs`, `std.sys.Env`, and `std.sys.Clock` and fail with `S3Error`. Presign operations need `std.sys.Net`, `std.sys.Fs`, `std.sys.Env`, and `std.sys.Clock` (they resolve credentials but send nothing). Builders and validators need no capabilities.

A typical client setup, reused below:

```blood
pub fn local_client() -> neotales.aws.s3.S3Client {
    let creds = neotales.aws.auth.AwsCredentials.new("test", "test")
    let cfg = neotales.aws.s3.S3Config.new("us-east-1", creds)
        .with_endpoint("http://127.0.0.1:4566")
        .with_force_path_style(true)
    neotales.aws.s3.S3Client.new(move cfg)
}
```

## Create, inspect, and delete buckets

```blood
pub fn bucket_flow() -> () needs { std.sys.Net, std.sys.Dns, std.sys.Fs, std.sys.Env, std.sys.Clock } fails { neotales.aws.s3.S3Error } {
    let client = local_client()
    defer neotales.aws.s3.S3Client.close(move client)
    client.create_bucket("photos")?
    let exists = client.bucket_exists("photos")?
    assert exists
    let buckets = client.list_buckets()?
    client.delete_bucket("photos")?
}
```

`head_bucket(bucket)` succeeds only when the bucket exists and is accessible; `bucket_exists` is the boolean form. `client.describe()` returns a secret-free summary of region, endpoint, and credential source.

## Put and get a text object with metadata

```blood
pub fn put_text(client: neotales.aws.s3.S3Client) -> () needs { std.sys.Net, std.sys.Dns, std.sys.Fs, std.sys.Env, std.sys.Clock } fails { neotales.aws.s3.S3Error } {
    let options = neotales.aws.s3.PutObjectOptions.new()
        .with_content_type("text/plain")
        .with_metadata("owner", "docs")
    let body: Vec<u8> = [104u8, 105u8]
    let result = client.put_object("photos", "hello.txt", body, options)?
    assert result.etag.len() > 0u64
}
```

## Read with range and conditional options

```blood
pub fn get_range(client: neotales.aws.s3.S3Client) -> neotales.aws.s3.GetObjectResult needs { std.sys.Net, std.sys.Dns, std.sys.Fs, std.sys.Env, std.sys.Clock } fails { neotales.aws.s3.S3Error } {
    let options = neotales.aws.s3.GetObjectOptions.new()
        .with_range("bytes=0-99")
        .with_if_match("\"abc123\"")
    client.get_object("photos", "hello.txt", options)?
}
```

`GetObjectResult` carries `body`, `content_type`, `etag`, `content_length`, `last_modified`, and `metadata`. `with_if_none_match(etag)` is the other conditional builder.

## Head and delete objects

```blood
pub fn head_and_delete(client: neotales.aws.s3.S3Client) -> () needs { std.sys.Net, std.sys.Dns, std.sys.Fs, std.sys.Env, std.sys.Clock } fails { neotales.aws.s3.S3Error } {
    let head = client.head_object("photos", "hello.txt")?
    assert head.content_length > 0u64
    client.delete_object("photos", "hello.txt")?
}
```

`delete_objects(bucket, keys)` deletes many keys in one request and returns `DeleteObjectsResult` with `deleted` and per-key `errors`.

## List objects with a prefix, following pagination

```blood
pub fn list_prefix(client: neotales.aws.s3.S3Client) -> neotales.aws.s3.ListObjectsV2Result needs { std.sys.Net, std.sys.Dns, std.sys.Fs, std.sys.Env, std.sys.Clock } fails { neotales.aws.s3.S3Error } {
    let options = neotales.aws.s3.ListObjectsV2Options.new()
        .with_prefix("incoming/")
        .with_max_keys(100u64)
    client.list_objects_v2("photos", options)?
}
```

`ListObjectsV2Result` carries `contents` (`Vec<ObjectSummary>`), `common_prefixes`, `is_truncated`, `next_continuation_token`, and `key_count`. Continue with `.with_continuation_token(token)`; `.with_delimiter("/")` and `.with_start_after(key)` are the other builders.

## Copy an object

```blood
pub fn copy_it(client: neotales.aws.s3.S3Client) -> neotales.aws.s3.CopyObjectResult needs { std.sys.Net, std.sys.Dns, std.sys.Fs, std.sys.Env, std.sys.Clock } fails { neotales.aws.s3.S3Error } {
    let src = neotales.aws.s3.ObjectRef.new("photos", "hello.txt")
    let dst = neotales.aws.s3.ObjectRef.new("photos", "archive/hello.txt")
    client.copy_object(src, dst)?
}
```

## Multipart: create, upload parts, complete

```blood
pub fn multipart(client: neotales.aws.s3.S3Client) -> neotales.aws.s3.CompleteMultipartUploadResult needs { std.sys.Net, std.sys.Dns, std.sys.Fs, std.sys.Env, std.sys.Clock } fails { neotales.aws.s3.S3Error } {
    let started = client.create_multipart_upload("photos", "big.bin",
        neotales.aws.s3.PutObjectOptions.new())?
    let part_one: Vec<u8> = [1u8]
    let uploaded = client.upload_part("photos", "big.bin", started.upload_id, 1u64, part_one)?
    let parts = [neotales.aws.s3.CompletedPart.new(1u64, uploaded.etag)]
    client.complete_multipart_upload("photos", "big.bin", started.upload_id, parts)?
}
```

`client.abort_multipart_upload(bucket, key, upload_id)` discards an unfinished upload. `UploadPartResult.with_part_number(result, n)` attaches the part number to a part result.

## Presign operations

```blood
pub fn links(client: neotales.aws.s3.S3Client) -> Vec<str> needs { std.sys.Net, std.sys.Fs, std.sys.Env, std.sys.Clock } fails { neotales.aws.s3.S3Error } {
    let get = client.presign_get_object("photos", "hello.txt", 3600u64)?
    let put = client.presign_put_object("photos", "hello.txt", 3600u64)?
    let del = client.presign_delete_object("photos", "hello.txt", 3600u64)?
    let head = client.presign_head_object("photos", "hello.txt", 3600u64)?
    [get, put, del, head]
}
```

Every presign method has an `_at` twin that takes an explicit `amz_date` string, and `presign_for(client, method, bucket, key, expires_s, amz_date)` covers any other method.

## Let the credential chain resolve credentials

```blood
pub fn chained_client() -> neotales.aws.s3.S3Client {
    let cfg = neotales.aws.s3.S3Config.new_with_chain(
        "us-east-1", neotales.aws.auth.DefaultAwsCredentialChain.standard())
    neotales.aws.s3.S3Client.new(move cfg)
}
```

`client.resolve_credentials()` runs the chain on demand (needs `Net`, `Fs`, `Env`, `Clock`). Swap sources later with `S3Config.with_credential_chain` or `with_credentials`.

## Validate names before building a config

```blood
neotales.aws.s3.validate_bucket_name("photos")?
neotales.aws.s3.validate_object_key("hello.txt")?
neotales.aws.s3.validate_aws_region("us-east-1")?
neotales.aws.s3.validate_endpoint_url("http://127.0.0.1:4566")?
```

`encode_object_key(key)` percent-encodes a key for path-style URLs. `content_md5_base64(body)` computes the base64 MD5 used by some endpoints.

## Read a mapped error without leaking secrets

Errors are `S3Error` variants such as `NoSuchKey`, `AccessDenied`, and `TlsNotSupported`. `S3Error.describe(err)`, `S3Error.kind(err)`, and `S3Error.message(err)` return secret-free one-liners; server diagnostics are capped at `MAX_DIAGNOSTIC_LEN` (256) bytes and scrubbed of credential material.
