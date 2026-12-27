# Changelog

Changes to the `neotales/blood` workspace are recorded here, newest first. Blood is pre-alpha and has no backward compatibility before 1.0, so breaking changes can appear in any release.

## v0.0.3

### Breaking changes

- Isolated the `neotales.os.env` C FFI (`blood_env_os_*`, `unsafe_get_var`, `unsafe_set_var`, `unsafe_unset_var`, `Sys`) into the opt-in `neotales.os.env.unsafe` package (`lib/os/env_unsafe`). `neotales.os.env` is now pure Blood. Pure dependents that previously needed FFI only through `neotales.os.env` no longer propagate it: `neotales.aws.auth`, `neotales.aws.s3`, `neotales.azure.auth`, `neotales.gcp.auth`, `neotales.docker.compose`, and `neotales.exec_script` no longer declare `allow_ffi: true` for that path. Consumers that need the unsafe functions must depend on `neotales.os.env.unsafe` directly and grant `allow_ffi: true`.

### Packaging

- Declared explicit `version: "0.0.3"` in all 79 `lib/**/package.blood` manifests.
- Enforced uniform explicit versions in `eng/check-dep-caps.vts` (Invariant 4): every package must declare a non-empty `version: "<semver>"` and all workspace packages must share the same version string. The check runs in CI with its `--self-test` suite.

### Documentation

- Updated all `blood pkg add` install commands to include `--name neotales.<...>` matching the package name in its manifest, keeping `--allow-ffi` on packages that require FFI.
- Documented the required root `workspace.blood` grant for `neotales.db.sqlite`: `Grant { via: ["neotales.db.sqlite", "bsqlite"], caps: [.Clock, .Fs, .Stdio] }`.
- Documented upstream `bsqlite` SQLite subset limits (`WITH RECURSIVE`, `CREATE TEMP TABLE`) in the `neotales.db.sqlite` README.

## v0.0.2

### Packaging

- Aligned runtime `Dep` capability grants across all workspace manifests: `neotales.crypto` (`.Random`), `neotales.uuid` (`.Random`, `.Clock`), `neotales.exec` (including `.Scheduler`), and `allow_ffi: true` propagation where a dependency requires FFI.
- Added `eng/check-dep-caps.vts` as a CI gate in `.github/workflows/ci.yml`, covering incoming-edge caps consistency, transitive caps closure, and transitive `allow_ffi` closure.

### Fixes

- Fixed cross-OS tests in `neotales.linux.keyring`, `neotales.vaults`, and `neotales.win.acl`.

## v0.0.1

### Packaging

- Added explicit `caps` on the `neotales.exec_script` and `neotales.run_script` sibling edges in their manifests.

## v0.0.0

Initial 78-package tagged baseline. Breaking changes from the pre-tag `vendor/blood` snapshots are listed below.

### Breaking changes: `fails {}` additions

- `neotales.db`: added `fails {}` to `Value.to_literal`, `migration_lock_sql`, `migration_unlock_sql`, and `split_mssql_batches`.
- `neotales.amqp`: added `fails {}` to `plain_sasl_response`.

### Breaking changes: `move` and `mut` signature changes

- `neotales.args`: `Args.from_vec(move values)`.
- `neotales.exec`: `Pipeline.pipe(move cmd)`.
- `neotales.amqp`: `AmqpFrame.new` takes `move payload`; `AmqpConnection.config` takes `mut`.

### Breaking changes: `neotales.nats` removals and stricter parsing

- Removed `append_bytes`, `parse_json_wire_bytes`, and `json_wire_is_list`.
- `json_wire_str` and `json_wire_u64` no longer coerce across types.
- The wire decoder enforces strict UTF-8, CRLF, and header caps.

### Capability expansions

- `neotales.exec.Pipeline.{run,output}` added `std.sys.Clock` (and `.Scheduler`).
- `neotales.nats.NatsClient.connect` added `std.sys.Dns`.
