# neotales.aws.s3

Signs S3 requests with SigV4 and provides bucket, object, multipart, and presigned-URL operations.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/aws/s3 --name neotales.aws.s3
```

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

**Use local HTTP endpoints only for live requests.** HTTPS fails closed because Blood has no TLS transport. Request and response bodies are buffered in memory.

## Licence

[MIT](../../../LICENSE.md)
