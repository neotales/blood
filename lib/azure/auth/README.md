# neotales.azure.auth

Acquires and caches Azure Entra ID and managed identity access tokens.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/azure/auth --name neotales.azure.auth
```

Depends on `neotales.crypto` (RSA signing for certificate credentials), `neotales.os.env`, and `neotales.exec` (the opt-in Azure CLI credential). Set `allow_ffi: true` for the `neotales.os.env` dependency in your manifest. HTTPS currently fails closed with `UnsupportedTls` because this package ships no TLS transport: use only permitted loopback test endpoints or the link-local IMDS endpoint for live token calls.

## What you can do

**Acquire a token by scope.** ✨ The standard chain checks environment credentials, then managed identity. `DEFAULT_SCOPE` is `https://vault.azure.net/.default`.

```blood
let chain = neotales.azure.auth.DefaultAzureCredential.standard()
defer neotales.azure.auth.DefaultAzureCredential.close(move chain)
let token = chain.token("https://vault.azure.net/.default")?
assert !token.describe().contains(token.token)
```

**Check expiry without printing the token.** `AccessToken.describe` is secret-free; `is_expired` and `needs_refresh` take an explicit epoch so tests can pin the clock. 🔒

```blood
let token = neotales.azure.auth.AccessToken.new("opaque-token-value", 1893456000i64)
assert token.is_expired(1893456000i64)
assert !token.is_expired(1700000000i64)
```

**Build one provider directly.** Client-secret, client-certificate, workload-identity, managed-identity, environment, and Azure CLI credentials each expose `token(scope)` and `token_at(scope, now_epoch_s)`.

```blood
pub fn secret_token() -> neotales.azure.auth.AccessToken needs { std.sys.Net, std.sys.Clock } fails { neotales.azure.auth.AzureAuthError } {
    let cred = neotales.azure.auth.ClientSecretCredential.new("tenant-id", "client-id", "client-secret-value")
    cred.token("https://vault.azure.net/.default")?
}
```

See the [recipes](docs/recipes.md) for chain, provider, cache, and JWT patterns, and the [reference](docs/reference.md) for sources, limits, and the supported vs not yet supported table.

## Licence

[MIT](../../../LICENSE.md)
