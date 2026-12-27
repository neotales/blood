# neotales.vaults

Provides one secrets API over local encrypted stores, OS keyrings, and remote secret managers.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/vaults --name neotales.vaults
```

Dependencies on `neotales.os.keyring` and `neotales.os.env` require `allow_ffi: true`. Remote HTTPS operations fail closed because Blood does not yet provide TLS; plaintext HTTP is restricted to numeric loopback unless trusted code opts in.

## What you can do 🔐

**Store a secret in an encrypted local file.** Provide the backend layer before calling the service helpers.

```blood
provide { std.sys.Host } {
    let vault = neotales.vaults.LocalJsonVault.new("/var/lib/app/secrets.json", passphrase)
    provide { neotales.vaults.LocalJsonVaultLayer(vault) } {
        neotales.vaults.vault_set("api/key", neotales.vaults.SecretValue.from_text(secret))?
        let stored = neotales.vaults.vault_get("api/key")?
    }
}
```

**Check backend capabilities.** `ensure` is atomic only on backends that advertise `EnsureSecret`.

```blood
let supported = neotales.vaults.vault_capabilities()?.supports(.EnsureSecret)
```

## Licence

[MIT](../../LICENSE.md)
