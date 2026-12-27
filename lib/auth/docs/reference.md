# Reference

Capability map for `neotales.auth`, from `blood map --sig --in lib/auth`.

## Supported

| Area | Surface |
| --- | --- |
| Tenants and users | `create_tenant`, `register`, `normalize_email`, `valid_email_shape` |
| Password sign-in | `sign_in` returning `.Session` or `.MfaRequired`, lockout policy in `AuthPolicy.default()` (24 h sessions, 5 failures to 15 min lock, 30 min proofs) |
| Sessions | `resolve_session`, `rotate_session`, `sign_out`, `list_sessions`, `Session.is_live`, `Session.is_mfa_verified` |
| MFA | `enroll_mfa`, `confirm_mfa`, `verify_mfa`, `verify_recovery_code`, `regenerate_recovery_codes`, `totp`, `hotp`, `verify_totp`, `verify_hotp`, `seal_secret`, `open_secret` |
| API keys | `create_api_key_for`, `verify_api_key`, `revoke_api_key`, `ApiKey.is_live`, `mask_api_key` |
| Service accounts | `create_service_account` |
| Invitations and proofs | `invite`, `accept_invitation`, `issue_verify_email`, `verify_email`, `request_password_reset`, `reset_password`, `magic_link`, `sign_in_with_magic_link`, `issue_proof` |
| RBAC | `check_role`, `check_permission`, `evaluate_access`, `require_role`, `require_permission`, `SEEDED_ROLES` |
| Password hashing | `PasswordHasher.default()`, `hash`, `verify`, `needs_rehash`, `hash_pbkdf2`, dummy verify helpers |
| Offline JWT verification | `JwtVerifier.with_algorithms`, `.only`, `.verify`, `.with_clock_skew`; signers `sign_hs256`, `sign_hs384`, `sign_hs512`, `sign_es256`, `sign_es384`, `sign_eddsa` |
| Stores | `AuthStore` service, `MemoryAuthStore` layer, `DbAuthStore` layer, `apply_auth_schema`, `auth_migration_module` |
| Privacy helpers | `format_email_for_log`, `format_ip_for_audit`, `redact_email`, `truncate_ip`, `mask_token`, `mask_secret`, `mask_password_hash` |

All engine methods take explicit Unix-second `now` values and need
`{ AuthStore, AuditHook, std.sys.Random, std.sys.Clock }` unless noted on
the signature (read-only checks need only `AuthStore`).

## Not yet supported

| Capability | Status |
| --- | --- |
| OAuth 2.0 and OpenID Connect provider flows in this package | Not here: use `neotales.auth.oidc` |
| HTTP routes in this package | Not here: use `neotales.auth.web` |
| Passwordless sign-in beyond magic links | Magic link only (`magic_link`, `sign_in_with_magic_link`); no WebAuthn or passkey API in `src/` |
| Social login providers | Not in `src/`; OIDC relying-party helpers live in `neotales.auth.oidc` (`RpConfig`, `start_login`) |
| JWT issuance as a service | Only the low-level `sign_*` helpers; token policy and claims are the caller's |
| Zeroization of password or token strings on drop | Not provided: `str` values cannot be wiped by this package; minimise copies and never log raw tokens |

## Error shape

`AuthError.describe(err)` renders a human string. Variants used across the
engine include invalid credentials, expired or invalid tokens, lockout and
unsupported algorithm cases. Catch specific variants in tests with the
`try { ... } catch { ... }` form; never log the raw token that caused a
failure.

Security note: Blood and its crypto are pre-alpha and unaudited. Do not use
this package for production secrets.
