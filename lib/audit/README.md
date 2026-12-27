# neotales.audit

Records structured audit events, applies privacy rules, and routes them to memory, log, database, or hash-chain sinks.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/audit --name neotales.audit
```

## What you can do

**Build a validated event.** `new_at` accepts a UUID and Unix nanoseconds for deterministic records. 🧾

```blood
let record = neotales.audit.AuditRecord.new_at(
    "auth.sign_in",
    neotales.uuid.Uuid.parse("01890f3a-3c2a-7b1d-8e5f-0123456789ab")?,
    1700000000000000000i64,
).with_outcome(.Denied).with_user_name("ada@example.com")
record.validate()?
```

**Redact personal fields.** Pipeline privacy runs after enrichment, so enrichers cannot reintroduce unmasked values.

```blood
let policy = neotales.audit.PrivacyPolicy.with_modes(.Masked, .Subnet)
let safe_record = policy.apply(record)
```

Hash-chain verification uses Blood's unaudited pre-alpha crypto. Do not treat it as a production tamper-evidence root.

## Licence

[MIT](../../LICENSE.md)
