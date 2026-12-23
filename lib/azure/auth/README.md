# neotales.azure.auth

Azure identity for Blood libraries: Entra ID token acquisition with
per-scope caching, over a plain HTTP/1.1 client. Blood 0.0.19 has no
TLS transport yet, so `https://` endpoints fail closed with
`UnsupportedTls` — never a silent downgrade to plaintext. Local
loopback endpoints (`http://127.0.0.1:<port>`) and IMDS
(`http://169.254.169.254`) are configurable for testing; production
Entra authorities are HTTPS and will fail closed until TLS lands.

## Credentials

- `ClientSecretCredential` — OAuth2 `client_credentials` grant.
- `ClientCertificateCredential` — RFC 7523 RS256 `client_assertion`
  with `x5t` / `x5t#S256` thumbprints; key from PKCS#8/PKCS#1 PEM or
  `neotales.crypto.RsaPrivateKey` + certificate DER.
- `WorkloadIdentityCredential` — federated token file exchange.
- `EnvironmentCredential` — dispatches on `AZURE_TENANT_ID`,
  `AZURE_CLIENT_ID`, `AZURE_CLIENT_SECRET`,
  `AZURE_CLIENT_CERTIFICATE_PATH`, `AZURE_FEDERATED_TOKEN_FILE`, and
  `AZURE_AUTHORITY_HOST`, from a snapshot or the process env.
- `ManagedIdentityCredential` — all three MSI flows: VM IMDS
  (`Metadata: true`), App Service / Container Apps
  (`X-IDENTITY-HEADER`), and Azure Arc 401 challenge-response
  (challenge file validated under an allowed directory, default
  `/var/opt/azcmagent/tokens`).
- `AzureCliCredential` — `az account get-access-token` via
  `neotales.exec.Command`, with an injectable mock runner for tests.
- `DefaultAzureCredential` — Environment → Workload Identity →
  Managed Identity → Azure CLI chain with per-scope `TokenCache`
  (120s early-refresh window by default).

`AccessToken.describe()` and `AzureAuthError.describe()` never carry
tokens, client secrets, JWT assertions, identity headers, or Arc
challenge keys.
