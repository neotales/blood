# Recipes

`neotales.vaults` exposes one `Vault` service over local and remote
backends. Provide a backend layer, then call the `vault_*` helpers.
Remote HTTPS operations fail closed because Blood does not yet provide
TLS: plaintext HTTP is restricted to numeric loopback unless trusted code
opts in with `with_allow_insecure_http(true)`.

## Store a secret in an encrypted local file

```blood
provide { std.sys.Host } {
    let vault = neotales.vaults.LocalJsonVault.new("/var/lib/app/secrets.json", passphrase)
    provide { neotales.vaults.LocalJsonVaultLayer(vault) } {
        neotales.vaults.vault_set("api/key", neotales.vaults.SecretValue.from_text(secret))?
        let stored = neotales.vaults.vault_get("api/key")?
        assert stored.value.to_text() == .Some(secret)
        assert neotales.vaults.vault_exists("api/key")?
        let names = neotales.vaults.vault_list("api/")?
        neotales.vaults.vault_delete("api/key")?
    }
}
```

`LocalJsonVault.new(path, passphrase)`, `.new_with_kdf(path, passphrase,
mem_kib, iterations)` and `.for_tests(path, passphrase)` (weaker KDF, tests
only). File writes need `{ std.sys.Fs, std.sys.Random }` from the layer.

## Check capabilities before relying on a backend

```blood
let caps = neotales.vaults.vault_capabilities()?
assert caps.supports(.GetSecret)
assert caps.supports(.EnsureSecret)
```

`Capability` variants: `GetSecret`, `SetSecret`, `EnsureSecret`,
`UpdateSecretMetadata`, `GetCertificate`, `SetCertificate`, `GetKey`,
`SetKey`, `ListSecrets`, `ListCertificates`, `ListKeys`, `RemoveSecret`,
`RemoveCertificate`, `RemoveKey`. `ensure` is atomic only on backends
that advertise `EnsureSecret`; check first so a port from one backend to
another does not silently change semantics.

```blood
let record = neotales.vaults.vault_ensure("api/key", neotales.vaults.SecretValue.from_text("first"))?
let again = neotales.vaults.vault_ensure("api/key", neotales.vaults.SecretValue.from_text("second"))?
assert again.value.to_text() == .Some("first")
```

## Use age-encrypted and OS keyring backends

```blood
let age_vault = neotales.vaults.AgeJsonVault.from_passphrase("app.age.json", passphrase)?
provide { neotales.vaults.AgeJsonVaultLayer(age_vault) } {
    neotales.vaults.vault_set("api/key", neotales.vaults.SecretValue.from_text(secret))?
}
```

`AgeJsonVault.from_passphrase_work_factor(path, passphrase, work_factor)`
tunes the scrypt cost; `AgeJsonVault.new(path, recipients, identities)`
uses age recipients and identities instead of a passphrase, and
`new_x25519(path, identity)` takes an X25519 identity.
`AgeSqliteVault` mirrors the same constructors over SQLite storage
(`AgeSqliteVaultLayer`). `OsKeyringVault.new(service)` and
`OsKeyringVaultLayer(service)` use the operating system keyring and need
the `neotales.os.keyring.Keyring` service.

KeePass: `KeePassVault.new(path, credentials)` is read-only by default;
`KeePassVault.with_writes(path, credentials)` and
`new_with_options(path, credentials, allow_writes, write_options)` enable
writes. `vault.allows_writes()` reports the mode.

## Open a backend by URI

```blood
let registry = neotales.vaults.VaultRegistry.new().with_passphrase(passphrase)
let opened = registry.open("local-json:///var/lib/app/secrets.json")?
provide { neotales.vaults.OpenedVaultLayer(opened) } {
    let stored = neotales.vaults.vault_get("api/key")?
}
```

`open_vault_uri(registry, uri_text)` is the free-function form.
Schemes: `local-json`, `age-json`, `age-sqlite`, `keepass`, `keyring`
(also `os`), `aws-sm` (also `aws`, `aws-ssm`), `azure-kv` (also
`azure`), `gcp-sm` (also `gcp`), `vault`, `infisical`, and `vaultwarden`
(also `bitwarden`). Parse one with `parse_vault_uri(text)` and inspect
`VaultUri.scheme`, `.param(name)` and `.has_param(name)` without opening
anything. Registry builders inject credentials:
`with_aws_credentials(creds)`, `with_azure_token(token)`,
`with_gcp_token(token)`, `with_vault_token(token)`,
`with_infisical_token(token)`, `with_vaultwarden(token, keys)`,
`with_keepass_writes(enabled)`, `with_allow_insecure_http(enabled)`.

## Talk to remote managers directly

```blood
let hv = neotales.vaults.HashiCorpVault.new_v2(
    "https://vault.example.com:8200", "vault-token", "kv")?
let record = hv.get("api/key")?
hv.set("api/key", neotales.vaults.SecretValue.from_text("hv-secret"))?
```

Constructors per backend (each has a matching `...Layer`): AWS
`AwsSecretsManagerVault.new(endpoint, region, creds)` and `AwsSsmVault`
share `new_default_chain(endpoint, region)`; Azure
`AzureKeyVault.new(endpoint, name, token)`; GCP
`GcpSecretManagerVault.new(endpoint, project, token)`; Infisical
`InfisicalVault.new(endpoint, token, workspace)` with
`.with_environment(env)` and `.with_secret_path(path)`; Vaultwarden
`VaultwardenVault.new(endpoint, token, keys)`,
`.new_master(endpoint, token, creds)` and `.with_writes_enabled(bool)`.
Every remote constructor chain has `new_default_chain` where a default
credential chain exists, plus `with_allow_insecure_http(bool)` on the
value for loopback HTTP test servers.

## Generate secret material

```blood
let password = neotales.vaults.generate_password(
    neotales.vaults.PasswordOptions.new().with_size(20u64))?
let hex_token = neotales.vaults.generate_hex(32u64)?
let text = neotales.vaults.generate_password_text(
    neotales.vaults.PasswordOptions.new().with_size(24u64).with_symbols(true))?
```

`PasswordOptions` builders: `with_size`, `with_lower`, `with_upper`,
`with_digits`, `with_symbols`, `with_chars`. Also `generate_bytes(n)`,
`generate_alphanumeric(n)` and `generate_base64(n)`, all needing
`std.sys.Random` and failing with `VaultError`.

## Wipe secret values

`SecretValue.wipe(mut value)` zeroes the byte buffer, and
`VaultwardenKeys.wipe(keys)` does the same for Vaultwarden key material.
`SecretValue.describe` and `SecretRecord.describe` redact contents, as do
`HttpRequest.redacted_headers` and `HttpResponse.redacted_headers` in
`http_util.blood`, so backend values are safe to log for debugging.

`neotales.config` consumes this surface through `add_vault(keys, prefix)`
and `add_vault_local(vault, keys, prefix)`.
