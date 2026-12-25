# neotales.vaults (Blood)

One provider-neutral secrets API — `get`, `set`, `ensure`, `delete`,
`list`, `exists`, `capabilities` — over twelve backends: encrypted
local files (passphrase JSON, age JSON/SQLite, KeePass), the OS
keyring, and the cloud/remote secret managers (AWS Secrets Manager,
AWS SSM Parameter Store, Azure Key Vault, GCP Secret Manager,
HashiCorp Vault/OpenBao KV, Infisical, and Vaultwarden/Bitwarden).

Every backend speaks the same `(key, value)` contract through the
unified `Vault` service (`src/core.blood`), so callers `provide` a
backend layer once and then use the `vault_get` / `vault_set` /
`vault_ensure` / `vault_delete` / `vault_list` / `vault_exists` /
`vault_capabilities` helpers without knowing which provider is
underneath. A `VaultRegistry` additionally opens any backend by URI
(`local-json://…`, `aws-sm://…`, `vault://…`, …) from one shared
options value, and an `OpenedVault` dispatches the same operations
over whichever backend it holds.

> **Security note — plain HTTP only, for now.** Blood has no TLS
> transport yet, so every remote provider **fails closed** on
> `https://` endpoints with `VaultError.TlsNotSupported` (the check
> runs before any credential is signed or any byte is dialled, so
> credentials are never downgraded to plaintext). Plain `http://`
> is additionally restricted **programmatically** to numeric
> loopback hosts (`127.0.0.0/8`, `::1` — hostnames such as
> `localhost` are not trusted): a non-loopback plaintext endpoint
> fails with `PermissionDenied` before any dial. The only way
> around it is the explicit, code-level opt-in
> `with_allow_insecure_http(true)` on the vault (or the registry),
> never a URI parameter. Plain-`http://` endpoints are therefore
> intended for loopback emulators and local development (Floci, a
> loopback `vault dev` server, a local Infisical clone, …). See
> [TLS / Security](#tls--security) below.

## Install

This package lives at `lib/vaults` in the `neotales/blood`
workspace. Consume it from another Blood package with:

```sh
blood pkg add github:neotales/blood@v0.1.0 --path lib/vaults
```

All symbols live in the `neotales.vaults` namespace. Runtime
dependencies (declared in `package.blood`): `neotales.crypto`,
`neotales.age`, `neotales.keepass`, `neotales.os.keyring` (FFI),
`neotales.db` + `neotales.db.sqlite`, `neotales.aws.auth`,
`neotales.azure.auth`, `neotales.gcp.auth`, and `neotales.os.env`.
`neotales.test_containers_lite` is a test-only dependency used by
the live emulator tests.

Cloud vaults built over a credential **chain** are linear values:
consume each one exactly once with its `close(move vault)`
(usually `defer …close(move vault)` right after construction).
Static-credential vaults expose the same `close` for uniformity.

## The unified `Vault` service

Provide any backend's layer at the root, then call the plain
helpers. `list` takes a key prefix (empty lists everything) and
returns keys + metadata only, never values. `ensure` returns the
current secret, creating it from the supplied value only when
absent. `Capability.EnsureSecret` is advertised **only** where
the backend has an atomic create-if-absent (local file vaults,
AWS Secrets Manager `CreateSecret`, SSM `Overwrite: false`, GCP
shell-then-version, HashiCorp KV v2 `cas: 0`, Infisical
create-`POST`); everywhere else (Azure, HashiCorp KV v1,
Vaultwarden, OS keyring) `ensure` is a best-effort
read-then-write convenience that is deliberately **not**
advertised, because a concurrent writer can win the race in
between. Keys must be non-empty, at most 1024 bytes, free of
controls/backslashes, and have no empty, `.`, or `..`
`/`-separated segment (so no leading/trailing `/` — SSM
parameter names therefore omit their customary leading slash).

```blood
test "example" {
    provide { std.sys.Host } {
        let vault = LocalJsonVault.new("/tmp/vaults/app.json", "correct horse battery staple")
        provide { LocalJsonVaultLayer(vault) } {
            vault_set("api/key", SecretValue.from_text("s3cr3t"))?
            let rec = vault_get("api/key")?
            assert vault_exists("api/key")?
            assert vault_capabilities()?.supports(.EnsureSecret)
            vault_delete("api/key")?
        }
    }
}
```

Every provider also exposes the same operations directly
(`LocalJsonVault.get(vault, key)`, or dot-call `vault.get(key)`),
which is what the examples below use inside `provide { std.sys.Host }`
scopes. Secret bytes travel as `SecretValue` (redacted by
`describe`, zeroable with `wipe`); errors are the message-free
`VaultError` taxonomy (`NotFound`, `AlreadyExists`, `Unauthorized`,
`TlsNotSupported`, … — see `src/error.blood`), so an error value can
never leak a secret, token, or internal path when logged.

## Provider matrix

| Scheme(s) | Backend type | Auth | Capabilities | Notes |
| --- | --- | --- | --- | --- |
| `local-json://` | `LocalJsonVault` | passphrase (Argon2id + AES-256-GCM envelope) | get/set/ensure/list/remove | Whole document sealed; private (`0600`, synced) atomic saves, bounded no-follow reads. No network. |
| `age-json://` | `AgeJsonVault` | age passphrase (scrypt), X25519, or SSH recipients/identities | get/set/ensure/list/remove | Whole document age-encrypted (ASCII armor); names stay inside the ciphertext. |
| `age-sqlite://` | `AgeSqliteVault` | age passphrase/X25519/… | get/set/ensure/list/remove | Each value individually age-encrypted in a `vault_secrets` SQLite table; key/expiry/enabled columns in plaintext. |
| `keepass://` | `KeePassVault` | KeePass credentials (password/keyfile) | get/list; **read-only by default** — set/ensure/remove added only with writes explicitly enabled | Vault key = entry path (`group/title`); value = entry `Password` field (UTF-8 text). |
| `keyring://`, `os://` | `OsKeyringVault` | the provided `neotales.os.keyring.Keyring` layer | get/set/list/remove (ensure unadvertised: no atomic create-if-absent) | One fixed service name per vault; vault key = keyring account (plaintext in keyring metadata, unlike `rs/vaults` which hashes it). |
| `aws://`, `aws-sm://` | `AwsSecretsManagerVault` | SigV4 via `neotales.aws.auth` (static creds or default chain) | get/set/ensure/list/remove | JSON API (`secretsmanager.*`); values sent as `SecretBinary`. |
| `aws-ssm://` | `AwsSsmVault` | SigV4 via `neotales.aws.auth` (static creds or default chain) | get/set/ensure/list/remove | Values stored as `SecureString` parameters (`AmazonSSM.*`). Note: the canonical `VaultScheme.name()` for both AWS schemes is `aws-sm`; the registry distinguishes SSM from the raw `aws-ssm` spelling. |
| `azure://`, `azure-kv://` | `AzureKeyVault` | bearer token via `neotales.azure.auth` (static or default chain) | get/set/list/remove (ensure unadvertised) | Key Vault REST `…/secrets/{name}?api-version=7.4`; pagination `nextLink`s are origin-checked. |
| `gcp://`, `gcp-sm://` | `GcpSecretManagerVault` | bearer token via `neotales.gcp.auth` (static or default chain) | get/set/ensure/list/remove | Secret Manager REST; payloads base64 (`:addVersion`, `latest:access`). |
| `vault://` | `HashiCorpVault` | `X-Vault-Token` (+ optional namespace) | get/set/list/remove; ensure only on KV v2 | KV v2 (`new_v2`, default; ensure via `cas: 0`) or KV v1 (`new_v1`, no CAS); values under the `value` field. Listing is depth-bounded. |
| `infisical://` | `InfisicalVault` | bearer token | get/set/ensure/list/remove | Raw-secrets API scoped by workspace + environment + secret path. |
| `vaultwarden://`, `bitwarden://` | `VaultwardenVault` | bearer token + locally stretched master keys | get/list; **read-only by default** — writes only with `with_writes_enabled(true)` (ensure unadvertised) | Login ciphers (`type: 1`) whose passwords are type-2 cipherstrings (AES-256-CBC + HMAC-SHA256), encrypted locally. Cipher *names* travel in plaintext (server-side name matching); values never do. Trashed and non-login ciphers are filtered out. |

## TLS / Security

- **HTTPS fails closed.** All remote providers (AWS, Azure, GCP,
  HashiCorp, Infisical, Vaultwarden) default to their real
  `https://` service endpoints, and every operation on such an
  endpoint fails with `VaultError.TlsNotSupported` before dialling,
  until Blood's `tls.io` transport is available.
- **Plain HTTP is restricted to numeric loopback by code, not by
  convention** — Floci/Floci-AZ/Floci-GCP emulators, `vault dev`,
  local Infisical/Vaultwarden instances, and the in-tree loopback
  mock servers all qualify (`127.0.0.0/8` or `::1` literals;
  `localhost` and other DNS names do not). A non-loopback
  plaintext endpoint fails with `PermissionDenied` before any
  dial or signing. Trusting such an endpoint is possible only
  via the explicit `with_allow_insecure_http(true)` builder on
  the vault (or `VaultRegistry.with_allow_insecure_http`) in
  trusted code; URI parameters can never grant it. Outbound
  requests are also validated (RFC 9110 token method/header
  names, no controls or spaces in the request line, no
  `Transfer-Encoding`/`Connection` framing headers) and
  credential-bearing header values are redacted by substring
  (`secret`, `auth`, `key`, `token`, `cookie`, `session`, …).
- **Nothing secret is ever described.** `describe()` on every
  vault, `SecretValue`, `VaultUri`, `HttpRequest`, and
  `VaultRegistry` redacts or omits passphrases, tokens, and secret
  values; `VaultError` carries no message payload at all.
- **Local backends encrypt at rest**: `local-json` (Argon2id +
  AES-256-GCM, atomic saves), `age-json` / `age-sqlite` (age),
  KeePass (KDBX via `neotales.keepass`), OS keyring (delegates to
  the platform store).

## Examples per provider

All snippets assume they run inside a `provide { std.sys.Host }`
scope (plus the keyring layer where noted) in a test or a function
that `fails { VaultError }`, so `?` propagates vault errors.

### local-json — passphrase-encrypted JSON file

```blood
let vault = LocalJsonVault.new("/tmp/vaults/app.json", "correct horse battery staple")
vault.set("api/key", SecretValue.from_text("first"))?
assert vault.get("api/key")?.value.to_text() == .Some("first")
let ensured = vault.ensure("api/key", SecretValue.from_text("ignored"))?
assert vault.exists("api/key")?
assert vault.list("api/")?.len() == 1u64
vault.delete("api/key")?
provide { LocalJsonVaultLayer(vault) } {
    vault_set("via/service", SecretValue.from_text("layered"))?
}
```

`LocalJsonVault.new_with_kdf(path, passphrase, mem_kib, iterations)`
tunes Argon2id; `LocalJsonVault.for_tests(...)` uses deliberately
cheap parameters (tests/fixtures only).

### age-json — age-encrypted JSON file

```blood
// Passphrase (scrypt):
let vault = AgeJsonVault.from_passphrase("/tmp/vaults/app.age.json", "age-pass")?
vault.set("api/key", SecretValue.from_text("age-secret"))?

// …or an explicit X25519 identity (recipient = its public half):
let identity = neotales.age.X25519Identity.from_bytes([7u8, 7u8 /* …32 bytes… */])
let vault2 = AgeJsonVault.new_x25519("/tmp/vaults/app.age.json", identity)?
```

The general constructor is
`AgeJsonVault.new(path, recipients, identities)` for mixed
recipient sets. `from_passphrase_work_factor(path, passphrase, wf)`
sets the scrypt work factor (tests/fixtures).

### age-sqlite — age-encrypted values in SQLite

```blood
let vault = AgeSqliteVault.from_passphrase("/tmp/vaults/app.db", "sqlite-pass")?
vault.set("db/key", SecretValue.from_text("sqlite-secret"))?
assert vault.list("db/")?.len() == 1u64
provide { AgeSqliteVaultLayer(vault) } {
    assert vault_get("db/key")?.value.to_text() == .Some("sqlite-secret")
}
```

Same constructor family as `age-json`
(`new` / `from_passphrase` / `from_passphrase_work_factor` /
`new_x25519`).

### keepass — KeePass (KDBX) database, read-only by default

```blood
let creds = neotales.keepass.Credentials.from_password("keepass-pass")?
let vault = KeePassVault.new("/tmp/vaults/app.kdbx", creds)
assert !vault.capabilities().supports(.SetSecret)
assert vault.get("grp/app")?.value.to_text() == .Some("seeded-secret")
// Writes are refused (PermissionDenied) until explicitly enabled:
let writable = KeePassVault.new_with_options(
    "/tmp/vaults/app.kdbx", creds, true, neotales.keepass.WriteOptions.default())
writable.set("grp/new", SecretValue.from_text("written-secret"))?
```

### os_keyring — operating-system keyring

Requires a provided `neotales.os.keyring.Keyring` layer
(`Keyring.Auto` natively; `Keyring.Memory` in tests):

```blood
provide { neotales.os.keyring.Keyring.Auto } {
    let vault = OsKeyringVault.new("my.app")
    vault.set("api/key", SecretValue.from_text("ring-secret"))?
    assert vault.get("api/key")?.value.to_text() == .Some("ring-secret")
    provide { OsKeyringVaultLayer("my.app") } {
        assert vault_exists("api/key")?
    }
}
```

### aws-sm — AWS Secrets Manager (SigV4)

Static credentials (emulators/tests) or the
`neotales.aws.auth` default chain (environment, shared files, web
identity, ECS, IMDS). An empty `endpoint` selects the real
`https://secretsmanager.{region}.amazonaws.com` (fails closed per
the TLS note); point it at a loopback emulator locally.

```blood
let creds = neotales.aws.auth.AwsCredentials.new("test", "test")
let vault = AwsSecretsManagerVault.new("http://127.0.0.1:4566", "us-east-1", creds)
defer AwsSecretsManagerVault.close(move vault)
vault.ensure("api/key", SecretValue.from_text("first"))?
vault.set("api/key", SecretValue.from_text("rotated"))?
assert vault.get("api/key")?.value.to_text() == .Some("rotated")

// Production shape (default credential chain):
let prod = AwsSecretsManagerVault.new_default_chain("", "eu-west-1")
defer AwsSecretsManagerVault.close(move prod)
```

### aws-ssm — AWS SSM Parameter Store (SigV4, SecureString)

Identical constructor/chain shape to Secrets Manager; values are
stored as `SecureString` parameters.

```blood
let creds = neotales.aws.auth.AwsCredentials.new("test", "test")
let vault = AwsSsmVault.new("http://127.0.0.1:4566", "us-east-1", creds)
defer AwsSsmVault.close(move vault)
vault.set("api/key", SecretValue.from_text("ssm-secret"))?
assert vault.get("api/key")?.value.to_text() == .Some("ssm-secret")
vault.delete("api/key")?
```

### azure — Azure Key Vault

Static bearer token or the `neotales.azure.auth` default chain
(environment, workload identity, managed identity, Azure CLI). An
empty `endpoint` selects `https://{name}.vault.azure.net` (fails
closed); Floci-AZ serves the vault under a path prefix, hence the
endpoint below.

```blood
let vault = AzureKeyVault.new("http://127.0.0.1:4577/devstoreaccount1-keyvault", "devstoreaccount1", "disposable-token")
defer AzureKeyVault.close(move vault)
vault.set("api-key", SecretValue.from_text("first"))?
assert vault.get("api-key")?.value.to_text() == .Some("first")
assert vault.list("")?.len() == 1u64

// Production shape (default credential chain):
let prod = AzureKeyVault.new_default_chain("", "myvault")
defer AzureKeyVault.close(move prod)
```

### gcp — Google Secret Manager

Static bearer token or the `neotales.gcp.auth` default chain
(ADC file, metadata server, gcloud CLI). An empty `endpoint`
selects `https://secretmanager.googleapis.com` (fails closed).

```blood
let vault = GcpSecretManagerVault.new("http://127.0.0.1:4588", "test-project", "fixture")
defer GcpSecretManagerVault.close(move vault)
vault.ensure("api-key", SecretValue.from_text("first"))?
vault.set("api-key", SecretValue.from_text("rotated"))?
assert vault.get("api-key")?.value.to_text() == .Some("rotated")

// Production shape (default credential chain):
let prod = GcpSecretManagerVault.new_default_chain("", "my-project")
defer GcpSecretManagerVault.close(move prod)
```

### hashicorp — HashiCorp Vault / OpenBao KV

Auth is the `X-Vault-Token` header; KV v2 is the default.

```blood
let vault2 = HashiCorpVault.new_v2("http://127.0.0.1:8200", "vault-token", "kv")
vault2.set("api/key", SecretValue.from_text("v2-secret"))?
let ensured = vault2.ensure("api/key", SecretValue.from_text("ignored"))?
assert vault2.get("api/key")?.value.to_text() == .Some("v2-secret")

let vault1 = HashiCorpVault.new_v1("http://127.0.0.1:8200", "vault-token", "secret")
let namespaced = HashiCorpVault.with_namespace(vault1, "enterprise-ns")
```

### infisical — Infisical raw secrets

Scoped by workspace, environment (default `prod`), and secret
path (default `/`):

```blood
let vault = InfisicalVault.new("http://127.0.0.1:8080", "infisical-token", "workspace-1")
let scoped = InfisicalVault.with_secret_path(
    InfisicalVault.with_environment(vault, "prod"), "/backend")
scoped.set("API_KEY", SecretValue.from_text("infisical-secret"))?
assert scoped.get("API_KEY")?.value.to_text() == .Some("infisical-secret")
```

### vaultwarden — Vaultwarden/Bitwarden login ciphers

Read-only by default; values are encrypted locally with the
stretched keys (PBKDF2 over the lowercased email, then HKDF)
before anything reaches the server, stored as passwords of
login ciphers (`type: 1`) with a fixed non-secret username.
Cipher names are sent in plaintext for server-side matching
(names, never values, are exposed to the server operator).
Enable writes explicitly:

```blood
let keys = vaultwarden_derive_keys("user@example.com", "master-password", 600000u32)?
let vault = VaultwardenVault.new("http://127.0.0.1:8080", "vw-token", keys)
let writable = VaultwardenVault.with_writes_enabled(vault, true)
writable.set("api/key", SecretValue.from_text("cipher-secret"))?
assert writable.get("api/key")?.value.to_text() == .Some("cipher-secret")

// Equivalent one-shot construction from master credentials:
let vault2 = VaultwardenVault.new_master(
    "http://127.0.0.1:8080", "vw-token",
    VaultwardenMasterCredentials.new("user@example.com", "master-password", 600000u32))?
```

### VaultRegistry — open any backend by URI

`VaultRegistry` holds the shared, trusted options (passphrase,
tokens, static AWS credentials, Vaultwarden keys/writes, KeePass
writes, age work factor, and the non-loopback-HTTP opt-in) —
configured only through the `with_*` builders in code. URI query
parameters are **untrusted**: secret-bearing or trust-changing
ones (`passphrase`, `token`, `password`, `api_key`, `work_factor`,
`writes`) are rejected with `InvalidUri`, and only non-secret
routing parameters are honored (`endpoint`, `region`, `project`,
`mount`, `namespace`, `environment`, `workspaceId`, `secretPath`,
`kv`). A presented `endpoint` must be HTTPS or numeric-loopback
plaintext (unless the registry opted in via
`with_allow_insecure_http(true)`), and `kv` must be `v1` or `v2`.
Opening never touches the network. The returned
`OpenedVault` is linear — `defer OpenedVault.close(move opened)` —
and dispatches `get/set/ensure/delete/list/exists/capabilities`
uniformly (or via `OpenedVaultLayer` + the `vault_*` helpers).

```blood
let registry = VaultRegistry.new()
    .with_passphrase("registry-pass")
    .with_azure_token("azure-token")
    .with_gcp_token("gcp-token")
let local = registry.open("local-json:///tmp/vaults/app.json")?
defer OpenedVault.close(move local)
local.set("api/key", SecretValue.from_text("via-registry"))?
assert local.get("api/key")?.value.to_text() == .Some("via-registry")

let ring = registry.open("os://myservice")?
defer OpenedVault.close(move ring)

let sm = registry.open("aws-sm://my-vault/secrets/api-key")?
defer OpenedVault.close(move sm)
let ssm = registry.open("aws-ssm://my-vault/params/api-key")?
defer OpenedVault.close(move ssm)
let gcp = registry.open("gcp-sm://my-project/secrets/api-key")?
defer OpenedVault.close(move gcp)
let hv = registry.open("vault://kv/secrets/api-key?kv=v1")?
defer OpenedVault.close(move hv)
let inf = registry.open("infisical://workspace-1/secrets/API_KEY?environment=prod")?
defer OpenedVault.close(move inf)
```

URI grammar: `<scheme>://<host><path>?<query>` — see
`parse_vault_uri` / `VaultScheme` in `src/uri.blood`. For file
backends the path is the file path
(`local-json:///tmp/vaults/app.json`); for service backends the
host names the vault/account/project (or the keyring service,
mount, or workspace), and the path is addressing information
only — `open` does not select a secret from it, because every
operation takes its key explicitly. Fragments are rejected;
percent-escapes are decoded (DEL/C1 controls are refused);
`VaultUri.describe` redacts secret-bearing parameters and any
`userinfo@` in the host.

### Secret / password generation

OS randomness with unbiased rejection sampling; generated
passwords always include one character from each enabled group:

```blood
let pw: str = generate_password_text(PasswordOptions.default())?
let long: str = generate_password_text(PasswordOptions.new().with_size(32u64))?
let digits_only = PasswordOptions.new().with_size(24u64)
    .with_upper(false).with_lower(false).with_symbols(false)
let pin: str = generate_password_text(digits_only)?
let secret = generate_password(PasswordOptions.default())?   // SecretValue

let raw    = generate_bytes(32u64)?
let hex    = generate_hex(32u64)?          // 64 hex chars
let b64    = generate_base64(32u64)?       // standard base64
let alnum  = generate_alphanumeric(24u64)?
```

Invalid options (size `0` or > 4096, no enabled groups, size
smaller than the group count, degenerate custom alphabet) fail
with `VaultError.InvalidInput`.

## Testing

```sh
blood test lib/vaults --show-output   # unit + mock + live tests
blood check                           # whole-workspace check
blood lint lib/vaults                 # 0 findings required (currently 0)
```

Test layers in this package:

- **`src/vaults_tests.blood`** — offline unit tests (`MemFs`,
  fixed randomness/clock, memory keyring) plus loopback mock-HTTP
  servers exercising every remote provider's exact wire shape
  (SigV4 enforcement, Azure pagination, GCP shells/`pageToken`,
  HashiCorp CAS, Vaultwarden cipherstrings), the fail-closed
  HTTPS behaviour, URI parsing, and the registry. A dedicated
  hostile scenario covers ensure races (winner read-back, never
  clobbered), Infisical hidden values and approval responses,
  Azure pagination cycles, and HashiCorp folder cycles; unit
  tests cover key traversal, the loopback guard, outbound HTTP
  validation, sensitive-header redaction, registry parameter
  rejection, AWS code-based error classification, Azure
  `nextLink` origin checks, KeePass no-overwrite guarantees, and
  local size caps.
- **`src/vaults_live_tests.blood`** — ground-truth integration
  tests against the real Floci emulators via
  `neotales.test_containers_lite`, gated on `is_available()`
  with `defer c.stop()` on every container. Note the gate is an
  `if`/`else assert !is_available()`: where Docker is absent the
  test body does not run and the test reports a plain pass
  (there is no test-framework "skip" verdict), so a green run on
  a Docker-less host does **not** mean the live path was
  exercised — check the host actually has Docker:

  | Test | Image (must be cached locally) | Container port |
  | --- | --- | --- |
  | AWS Secrets Manager + SSM CRUD | `floci/floci:latest` | 4566 |
  | Azure Key Vault CRUD | `floci/floci-az:0.17.0` | 4577 |
  | GCP Secret Manager CRUD | `floci/floci-gcp:0.13.0` | 4588 |

  Each test publishes the emulator port ephemerally
  (`publish(port).wait_tcp(port, 30000)`), then polls a raw
  `GET /` (and the first `exists` probe) until the emulator's
  application — not just the Docker proxy — is answering, since
  `wait_tcp` alone can fire before the app listens. CRUD covered
  per provider: `set`, `get`, `exists`, prefix-`list`, `delete`,
  `ensure` semantics, updated-value readback, `NotFound` after
  delete, and the same operations through the unified `Vault`
  layer. No image pulls: run `docker pull` for the three tags
  above once on a fresh host. After a run, leftover test
  containers are findable (and should be absent) via
  `docker ps --filter label=neotales.test_containers_lite=true`.
