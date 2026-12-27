# neotales.gcp.auth

Authenticate to Google Cloud services using Application Default Credentials.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/gcp/auth --name neotales.gcp.auth
```

The dependency on `neotales.os.env` requires `allow_ffi: true` in your manifest.

## What you can do

- 🔑 Load and refresh Google access tokens from ADC sources.
- 🧰 Use the default credential chain or a specific source.

```blood
provide { std.sys.Host } {
    let credential = neotales.gcp.auth.MetadataServerCredential.new()
    let token = credential.token_at([], 1700000000i64)?
    token.describe()
}
```

The call uses the metadata server. Blood's HTTP client currently has no TLS transport, so HTTPS token endpoints fail with `UnsupportedTls`.

## Credential sources

The default chain checks `GOOGLE_APPLICATION_CREDENTIALS`, the well-known ADC file, metadata, then the `gcloud` CLI. An explicitly configured credentials file that fails to load is terminal rather than silently falling through to another identity.

Credential files are bounded regular-file reads; symlinks at the final path component are refused. Workload Identity Federation and IAM impersonation are not implemented.

## Licence

[MIT](../../../LICENSE.md)
