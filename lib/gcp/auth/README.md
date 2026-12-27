# neotales.gcp.auth

Acquires and caches Google Cloud access tokens from Application Default Credentials sources.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/gcp/auth --name neotales.gcp.auth
```

Depends on `neotales.crypto` (RSA signing for service-account JWTs), `neotales.os.env`, and `neotales.exec` (the `gcloud` CLI credential). Set `allow_ffi: true` for the `neotales.os.env` dependency in your manifest. Blood's HTTP client currently has no TLS transport, so HTTPS token endpoints fail with `UnsupportedTls`; the metadata-server source uses plain HTTP to the metadata address by design.

## What you can do

**Acquire a token for a set of scopes.** 🔑 `DEFAULT_SCOPE` is `https://www.googleapis.com/auth/cloud-platform`. The standard chain checks `GOOGLE_APPLICATION_CREDENTIALS`, the well-known ADC file, the metadata server, then the `gcloud` CLI.

```blood
pub fn cloud_token() -> neotales.gcp.auth.GcpAccessToken needs { std.sys.Net, std.sys.Fs, std.sys.Env, std.sys.Process, std.sys.Clock } fails { neotales.gcp.auth.GcpAuthError } {
    let chain = neotales.gcp.auth.DefaultGcpCredentialChain.standard()
    defer neotales.gcp.auth.DefaultGcpCredentialChain.close(move chain)
    chain.token(["https://www.googleapis.com/auth/cloud-platform"])?
}
```

**Use one source directly.** Service-account, authorized-user, metadata-server, and `gcloud` CLI credentials each expose `token(scopes)` and `token_at(scopes, now_epoch_s)`. 🧰

```blood
pub fn metadata_token() -> neotales.gcp.auth.GcpAccessToken needs { std.sys.Net, std.sys.Env, std.sys.Clock } fails { neotales.gcp.auth.GcpAuthError } {
    let credential = neotales.gcp.auth.MetadataServerCredential.new()
    credential.token([])?
}
```

**Detect a credential file by its contents.** `detect_credential_from_json` distinguishes service-account files from authorized-user files; `credential_from_json_file` reads and detects in one step. `token.describe()` never prints the token value. 🔒

```blood
pub fn detected(path: str) -> neotales.gcp.auth.DetectedCredential needs { std.sys.Fs } fails { neotales.gcp.auth.GcpAuthError } {
    neotales.gcp.auth.credential_from_json_file(path)?
}
```

See the [recipes](docs/recipes.md) for chain, provider, cache, and JWT patterns, and the [reference](docs/reference.md) for sources, limits, and the supported vs not yet supported table.

## Licence

[MIT](../../../LICENSE.md)
