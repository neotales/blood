# neotales.aws.auth

AWS SigV4 header signing, presigned URLs, and a credential chain over environment variables, shared config files, web identity, ECS, and IMDS.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/aws/auth --name neotales.aws.auth
```

Depends on `neotales.os.env` (the env-provider surface). Set `allow_ffi: true` for that dependency in your manifest. Plain `http://` credential endpoints are accepted only for IMDS and ECS link-local addresses (169.254.170.2, the IMDS address), or literal loopback hosts when a provider is built with `with_allow_http_loopback()`. `https://` endpoints fail closed with `UnsupportedTls` because this package ships no TLS transport; it never silently downgrades to plaintext.

## What you can do

**Presign a URL.** 🔏 Pass the target URL with a raw, unencoded path. The signer percent-encodes the path, merges any existing query, and rejects fragments and reserved `X-Amz-*` parameters. `expires_s` must stay within 1 to 604800 seconds.

```blood
let creds = neotales.aws.auth.AwsCredentials.new("AKIDEXAMPLE", "example-secret-access-key")
let scope = neotales.aws.auth.CredentialScope.new("20260101", "us-east-1", "s3")
let req = neotales.aws.auth.PresignRequest.new(
    scope,
    "GET",
    "https://examplebucket.s3.amazonaws.com/test.txt",
    "20260101T000000Z",
    3600u64,
    [],
)
let url = neotales.aws.auth.presign_url_with(creds, req)?
```

**Sign a request at the current time.** ✍️ `sign_request_now` derives the signing key, canonical request, and `Authorization` header from the current clock.

```blood
pub fn sign_get() -> neotales.aws.auth.SignedRequest needs { std.sys.Clock } fails { neotales.aws.auth.AwsAuthError } {
    let creds = neotales.aws.auth.AwsCredentials.new("AKIDEXAMPLE", "example-secret-access-key")
    let req = neotales.aws.auth.SigV4Request.get("/test.txt")
        .with_host("examplebucket.s3.amazonaws.com")
    neotales.aws.auth.sign_request_now(creds, "us-east-1", "s3", req)?
}
```

**Resolve credentials through the standard chain.** 🔗 The chain checks environment variables, shared files, web identity, ECS, then IMDS, caches the result, and shares one refresh between concurrent callers. `describe()` redacts the secret access key and any session token.

```blood
provide { std.sys.Host } {
    let chain = neotales.aws.auth.DefaultAwsCredentialChain.standard()
    let creds = chain.credentials()?
    let shown = creds.describe()
    neotales.aws.auth.DefaultAwsCredentialChain.close(move chain)
}
```

See the [recipes](docs/recipes.md) for signing, presigning, and per-provider patterns, and the [reference](docs/reference.md) for credential sources, limits, and the supported vs not yet supported table.

## Licence

[MIT](../../../LICENSE.md)
