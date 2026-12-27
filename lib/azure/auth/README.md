# neotales.azure.auth

Acquires and caches Azure Entra ID and managed identity access tokens.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/azure/auth --name neotales.azure.auth
```

## What you can do

**Acquire a token by scope.** The standard chain checks environment credentials, then managed identity. ✨

```blood
let chain = DefaultAzureCredential.standard()
defer DefaultAzureCredential.close(move chain)
let token = chain.token("https://vault.azure.net/.default")?
assert !token.describe().contains(token.token)
```

Set `allow_ffi: true` on this dependency. `allow_ffi: true` is required for `neotales.os.env`. HTTPS currently fails closed with `UnsupportedTls`; use only permitted loopback test endpoints or link-local IMDS.

## Licence

[MIT](../../../LICENSE.md)
