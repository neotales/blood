# neotales.aws.s3

Signs S3 requests with SigV4 and provides bucket, object, multipart, and presigned-URL operations.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/aws/s3 --name neotales.aws.s3
```

Depends on `neotales.aws.auth` for credentials and SigV4 signing. Live operations need `std.sys.Net`, `std.sys.Dns`, `std.sys.Fs`, `std.sys.Env`, and `std.sys.Clock`, and fail with `S3Error`, whose messages never contain credential material. HTTPS (the default `*.amazonaws.com` endpoints) is not yet usable: the client fails closed with `S3Error.TlsNotSupported` instead of downgrading to plaintext, so live calls currently target plain-HTTP endpoints. Request and response bodies are buffered in memory.

## What you can do

**Write and read binary objects.** Bodies stay as `Vec<u8>`. 🪣

```blood
let creds = neotales.aws.auth.AwsCredentials.new("test", "test")
let cfg = neotales.aws.s3.S3Config.new("us-east-1", creds)
    .with_endpoint("http://127.0.0.1:4566")
    .with_force_path_style(true)
let client = neotales.aws.s3.S3Client.new(move cfg)
defer neotales.aws.s3.S3Client.close(move client)
client.create_bucket("photos")?
let body: Vec<u8> = [0u8, 255u8]
client.put_object("photos", "hello.bin", body,
    neotales.aws.s3.PutObjectOptions.new())?
let object = client.get_object("photos", "hello.bin",
    neotales.aws.s3.GetObjectOptions.new())?
assert object.body == [0u8, 255u8]
```

**Use local HTTP endpoints only for live requests.** 🔒 HTTPS fails closed because Blood has no TLS transport.

**Upload in parts.** Create a multipart upload, send parts, then complete or abort it with the returned upload id. 🧩

```blood
let started = client.create_multipart_upload("photos", "big.bin",
    neotales.aws.s3.PutObjectOptions.new())?
let first = client.upload_part("photos", "big.bin", started.upload_id, 1u64, part_one)?
let done = client.complete_multipart_upload("photos", "big.bin", started.upload_id,
    [neotales.aws.s3.CompletedPart.new(1u64, first.etag)])?
```

**Presign a URL for someone else.** `presign_get_object` and its siblings build signed URLs without sending a request; the `_at` forms take an explicit `amz_date`.

```blood
pub fn download_link() -> str needs { std.sys.Net, std.sys.Fs, std.sys.Env, std.sys.Clock } fails { neotales.aws.s3.S3Error } {
    let creds = neotales.aws.auth.AwsCredentials.new("test", "test")
    let cfg = neotales.aws.s3.S3Config.new("us-east-1", creds)
    let client = neotales.aws.s3.S3Client.new(move cfg)
    defer neotales.aws.s3.S3Client.close(move client)
    client.presign_get_object("photos", "hello.bin", 3600u64)?
}
```

See the [recipes](docs/recipes.md) for bucket, object, multipart, copy, and presigned patterns, and the [reference](docs/reference.md) for every operation and the supported vs not yet supported table.

## Licence

[MIT](../../../LICENSE.md)
