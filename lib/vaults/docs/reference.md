# Reference

Capability map for `neotales.vaults`, from its `src/` signatures.

## Supported backends

| Backend type | Constructors | Layer |
| --- | --- | --- |
| Local encrypted JSON | `LocalJsonVault.new`, `.new_with_kdf`, `.for_tests` | `LocalJsonVaultLayer` |
| Age JSON | `AgeJsonVault.new`, `.new_x25519`, `.from_passphrase`, `.from_passphrase_work_factor` | `AgeJsonVaultLayer` |
| Age SQLite | `AgeSqliteVault.new`, `.new_x25519`, `.from_passphrase`, `.from_passphrase_work_factor` | `AgeSqliteVaultLayer` |
| OS keyring | `OsKeyringVault.new(service)` | `OsKeyringVaultLayer(service)` |
| KeePass | `KeePassVault.new`, `.with_writes`, `.new_with_options` | `KeePassVaultLayer` |
| AWS Secrets Manager | `AwsSecretsManagerVault.new`, `.new_default_chain`, `.new_with_chain` | `AwsSecretsManagerVaultLayer` |
| AWS SSM Parameter Store | `AwsSsmVault.new`, `.new_default_chain`, `.new_with_chain` | `AwsSsmVaultLayer` |
| Azure Key Vault | `AzureKeyVault.new`, `.new_default_chain`, `.new_with_chain` | `AzureKeyVaultLayer` |
| GCP Secret Manager | `GcpSecretManagerVault.new`, `.new_default_chain`, `.new_with_chain` | `GcpSecretManagerVaultLayer` |
| HashiCorp Vault and OpenBao KV | `HashiCorpVault.new_v1`, `.new_v2`, `.with_namespace` | `HashiCorpVaultLayer` |
| Infisical | `InfisicalVault.new`, `.with_environment`, `.with_secret_path` | `InfisicalVaultLayer` |
| Vaultwarden and Bitwarden | `VaultwardenVault.new`, `.new_master`, `.with_stretched_keys`, `.with_writes_enabled` | `VaultwardenVaultLayer` |

Every backend value exposes the same operations directly (`get`, `set`,
`ensure`, `delete`, `exists`, `list`, `capabilities`, `describe`) and the
shared service helpers `vault_get`, `vault_set`, `vault_ensure`,
`vault_delete`, `vault_exists`, `vault_list`, `vault_capabilities` run
over whichever layer is provided. URIs open any of them through
`VaultRegistry.open(uri)` and `parse_vault_uri(text)`.

## Capability honesty

`capabilities()` is queried, not assumed. The test suite asserts the OS
keyring does not advertise `EnsureSecret`
(`!OsKeyringVault.new("svc").capabilities().supports(.EnsureSecret)`), and
`vault_ensure` documents atomicity only on backends advertising it.
Certificate and key capabilities (`GetCertificate`, `SetKey` and friends)
exist in the `Capability` enum for backends that grow those operations;
secret operations above are the implemented surface.

## Transport honesty

Remote backends build HTTP requests with the helpers in `http_util.blood`
(`http_exchange`, `http_exchange_allow`). Plain HTTP endpoints are
rejected (`require_plain_http_endpoint`) except numeric loopback hosts,
unless trusted code calls `with_allow_insecure_http(true)` on the backend
or `VaultRegistry.with_allow_insecure_http(true)`. Blood does not yet
provide TLS, so HTTPS endpoints build and validate requests but transport
security depends on the runtime HTTP seam. This is the reason production
remote use must wait for the TLS story.

## Not yet supported

| Capability | Status |
| --- | --- |
| TLS transport for remote backends | Not provided by Blood yet; loopback HTTP only unless a trusted caller opts in |
| Certificate and key storage operations | Capability variants exist (`GetCertificate`, `SetKey`, `ListKeys`, ...) but no backend in `src/` implements certificate or key CRUD |
| Secret versioning and rollback API | No version parameter on `vault_get`; backends keep their own native versioning where the remote API has it |
| Dynamic secret leasing | Not in `src/` |
| Multi-backend federation in one `Vault` layer | Open one backend per layer; `VaultRegistry` opens one `OpenedVault` at a time |

Errors: `VaultError.describe(err)` and `.kind(err)` render failures
without echoing secret material (`redact_secret(text, secret)` is exported
for callers building their own messages). Key size limits:
`MAX_VAULT_KEY_BYTES`, `MAX_VAULT_PREFIX_BYTES`.

Blood and its crypto are pre-alpha and unaudited. Do not use this package
with production secrets until the TLS and audit story lands.
