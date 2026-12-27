# Reference

Capability map for `neotales.auth.web`, from its `src/` signatures.

## Supported

| Area | Surface |
| --- | --- |
| App layer | `AuthWebApp(cfg)` layer over `neotales.web.WebApp` |
| Route mounts | `mount_auth_routes`, `mount_admin_routes`, `dispatch_auth_route`, `dispatch_admin_route`, `dispatch_auth_web`, route-id constants `RT_*`, `ADM_*`, `AUTH_ROUTE_COUNT`, `ADMIN_ROUTE_COUNT` |
| Credential resolution | `AuthGuard.new(cfg)`, `.resolve(ctx)`, `.resolve_credentials(input)`, `credentials_from_ctx`, `principal_from_ctx`, `principal_from_credentials`, `optional_principal_from_ctx`, `bearer_is_api_key` |
| Principal checks | `AuthPrincipal.is_user`, `.has_role`, `.has_permission`; `require_auth`, `require_admin`, `require_mfa`, `require_scope`, `require_permission`, `require_role`, `require_any_role`, `require_tenant`, plus `*_ctx` forms that resolve first |
| Cookie handling | `auth_cookie_header`, `auth_cookie_options`, `clear_auth_cookie_header`, `with_auth_cookie`, `with_cleared_auth_cookie`, `AUTH_COOKIE_NAME`, `API_KEY_HEADER` |
| CSRF and origin | `enforce_cookie_csrf`, `enforce_origin`; cookie principals checked, API-key and Bearer principals exempt |
| Worker lanes | `auth_route_mask()`, `admin_route_mask()`, `new_auth_worker_pool(workers)`, `run_auth_worker_pool(pool)`, `worker_config(workers)` |
| Audit bridge | `VaelxAuditBridge`, `VaelxAuditHook` layer, `forward_event`, `forward_event_with`, `record_from_event` |
| Config | `AuthWebConfig.validate(cfg)`, `.now_unix(cfg)`, `.api_key_max_ttl(cfg)`, `check_tenant(cfg, tenant_id)` |

Resolution precedence is fixed: API key header, then Bearer token (API key
by prefix, else JWT when a verifier is configured), then session cookie.
An API-key principal has scopes and no roles; `require_admin` denies it.
A JWT principal gets roles and `mfa_verified` only when the config trusts
privilege claims; see `AuthPrincipal` field docs in `guard.blood`.

## Not yet supported

| Capability | Status |
| --- | --- |
| OIDC provider or relying-party routes | Not in this package: use `neotales.auth.oidc` |
| WebAuthn or passkey routes | No such routes or API in `src/` |
| Social login start and callback routes | Not in `src/` |
| Audit history endpoint | Not here: `neotales.audit.web` mounts `GET /audit` |
| Config snapshot route | Not here: `neotales.config.web` mounts it |

Blood, its crypto, `pkg/http` and `pkg/jwt` are pre-alpha and unaudited.
Do not use this package with production secrets.
