# neotales.keepass

> **Pre-alpha warning:** Blood itself is pre-alpha with no backward
> compatibility before 1.0, and Blood's crypto/TLS packages are
> unaudited and must not be used in production. This package depends
> on `neotales.crypto` (AES) and implements Salsa20 locally, so the
> same applies here: do not use `neotales.keepass` to protect real
> credentials in production until Blood and its crypto are audited.

Blood library for reading and writing KeePass databases (KDBX 4.0/4.1,
with legacy KDBX 3.0/3.1 read/write), including credentials and key
files, the KDBX wire formats, KeePass XML, path-based CRUD over the
group/entry tree, and TOTP/HOTP support.

The package depends on `neotales.crypto` (AES) and Blood `std`
(SHA-1/2, HMAC, Argon2, ChaCha20, gzip, Base64/32/hex encodings); it
re-implements no primitive that those already provide. The one
primitive implemented locally is Salsa20/20, used by the KeePass inner
protected-value stream.

## Supported

- **KDBX 4.0/4.1** read and write:
  - Outer ciphers AES-256-CBC (strict PKCS#7) and ChaCha20 (RFC 8439,
    counter 0).
  - KDFs Argon2d, Argon2id (version `0x13`), and AES-KDF.
  - Header SHA-256 + HMAC-SHA256 verification, HMAC-block payload
    stream with a verified terminator.
  - Inner-header binary pool; entry attachments reference it by index.
  - Inner protected-value streams: ChaCha20 and Salsa20, one
    continuous keystream in XML document order.
  - Compression: none or gzip.
  - `PublicCustomData` (VariantDictionary) round-trips.
- **KDBX 3.0/3.1** read and write (legacy, unauthenticated):
  AES-256-CBC + AES-KDF only, hashed-block stream, stream-start
  verification, legacy `Meta/Binaries` pool. Reading is gated behind
  `Limits.allow_kdbx3`.
- **VariantDictionary** (all seven value types) parse/serialize.
- **Key files**: XML v1.0 (base64), XML v2.0 (hex + SHA-256
  first-4-bytes `Hash` verification), raw 32-byte, 64-char hex, and
  the arbitrary-bytes SHA-256 fallback.
- **Credentials**: password, key file, or both; composite key is
  `SHA256(SHA256(password) || keyfile_bytes)` over present components.
- **Model + XML**: `KeePassDb`, `Meta`, `Group`, `Entry`, `Field`,
  `Attachment`, `Times`, `Uuid`, with standard-field getters/setters
  (`Entry.title()`, `Entry.set_password()`, ...). KeePass XML
  entity handling includes numeric character references and
  carriage-return preservation (`&#13;`).
- **Path CRUD**: `get_entry_by_path`, `set_entry` (creates
  intermediate groups), `create_group`, `delete_entry` (moves to the
  recycle bin when configured), `list_entries`,
  `find_group_by_path`, `get_group_by_path`. Matching is ASCII
  case-insensitive; an optional root-group-name prefix is stripped.
- **OTP**: RFC 4226 HOTP and RFC 6238 TOTP (SHA1/SHA256/SHA512) and
  `otpauth://` URI parse/format (6–8 digits, period, counter, issuer;
  secrets must decode to at least 16 bytes, duplicate known query
  parameters and cross-kind `period`/`counter` are rejected, and a
  query `issuer` must agree with any label issuer).
- **Resource limits**: `Limits.default()` / `Limits.strict()` cap
  header, XML, decompressed, inner-header, and block sizes, the
  number of blocks in a block stream, XML nodes/attributes/depth,
  binary records and their *cumulative* bytes (KDBX 3 pool, KDBX 4
  inner header, and every attachment resolved through a `Ref`), plus
  Argon2 memory/iterations/parallelism, the Argon2 total-work product
  `memory_kib * iterations`, and AES-KDF rounds. Header-declared
  sizes are checked against these budgets before the corresponding
  allocation or KDF work; Argon2 parameters must also satisfy
  `memory_kib >= 8 * parallelism` and `parallelism <= 16_777_215`.
- **Secret hygiene**: `KeepassError` carries no payloads;
  `describe()` and the redacted `std.Show` implementations on errors,
  `Credentials`, `KeyFile`, `Field`, `Entry`, `Group`, `Meta`,
  `KeePassDb`, `OtpUri`, `KdfParams`, headers, `InnerStream`, and
  `Limits` never print passwords, key material, or protected values
  (secret-named fields such as `password`/`otp`/`TOTP` are redacted
  case-insensitively even when unprotected). Owned byte buffers on
  the crypto paths are volatile-zeroized where reachable (AES-KDF
  cipher via `defer cipher.wipe()`, transformed/composite keys,
  block HMAC keys, inner-stream state, intermediates in KDF/key-file
  parsing). This is best-effort: Blood `str` values (passwords,
  field values, OTP secrets) cannot be zeroized, and copies made by
  value semantics are not reachable from a wipe call.

## Not supported

- Twofish or any other non-AES/ChaCha outer cipher; KDBX 2.x.
- Argon2 version `0x10` headers are parsed but derivation fails with
  `UnsupportedKdf` (the platform Argon2 primitive implements `0x13`).
- Argon2 secret-key/associated-data parameters (`K`/`A` dictionary
  entries) are rejected with `UnsupportedKdf` when non-empty.
- The `None` inner-stream cipher (id 0) is rejected on open and
  refused on save; protected values must use Salsa20 or ChaCha20.
  On legacy KDBX 3, padding and stream-start failures are both
  reported as the single `AuthenticationFailed` error.
- Challenge-response/hardware credentials (no provider trait in this
  port; use password and/or key file).
- XML features outside the modeled core — custom icons, custom data,
  AutoType, deleted objects, entry/group foreground/background
  extensions beyond the plain color strings — are ignored on read
  and dropped on save. If you open and re-save a foreign vault,
  those parts do not round-trip.

## Examples

### Open and save a vault

```blood
namespace app;

provide { std.sys.Host } {
    let creds = neotales.keepass.Credentials.from_password("hunter2")?
    let db = neotales.keepass.KeePassDb.open_file("vault.kdbx", creds)?
    let entry = neotales.keepass.get_entry_by_path(db, "Finance/Banks/Checking")?
    // entry fields are standard KeePass <String> fields:
    let user = neotales.keepass.Entry.username(entry)
    let pass = neotales.keepass.Entry.password(entry)

    neotales.keepass.KeePassDb.save_file(db, "vault.kdbx", creds)?
}
```

`save_file` writes atomically (same-directory temp file + rename via
`std.sys.Fs.write_atomic`; new files are created `0600`, while an
existing file keeps its permissions across the rename — ensure an
existing vault path is already `0600`). For in-memory workflows use
`KeePassDb.save_bytes` / `KeePassDb.open_bytes`. Saving always
generates a fresh master seed, KDF seed/salt, IV, and inner-stream
key, and emits KDBX 4.0.

### Create a database and edit entries by path

```blood
let db = neotales.keepass.KeePassDb.new()
db.meta.database_name = "Passwords"

neotales.keepass.create_group(mut db, "Finance/Banks")?

let e = neotales.keepass.Entry.with_title("Checking")
neotales.keepass.Entry.set_username(mut e, "alice")
neotales.keepass.Entry.set_password(mut e, "s3cr3t")   // stored protected
neotales.keepass.set_entry(mut db, "Finance/Banks/Checking", e)?

// Update in place, then read back (case-insensitive paths):
let got = neotales.keepass.get_entry_by_path(db, "finance/banks/checking")?
assert neotales.keepass.Entry.password(got) == "s3cr3t"

// List and delete (delete honors the recycle-bin settings in Meta):
let paths = neotales.keepass.list_entries(db, "Finance")
let removed = neotales.keepass.delete_entry(mut db, "Finance/Banks/Checking")
```

`set_entry` creates intermediate groups as needed and sets the
entry's `Title` field to the final path segment. Auto-created
entries/groups carry the zero UUID unless you assign one
(`Uuid.generate()`, needs `std.sys.Random`). (See the pre-alpha
warning at the top: this package is not for production vaults.)
`delete_entry` moves an entry to the recycle bin when configured; if
the configured recycle-bin group no longer exists it leaves the
database untouched and returns `false` rather than destroying the
entry. Path lookups that match both a literal subgroup named like
the root group and the root-stripped interpretation are ambiguous
and resolve to not-found instead of silently picking one.

### Password + key file, and custom write options

```blood
let creds = neotales.keepass.Credentials.from_password_and_keyfile_bytes("pw", keyfile_bytes)?
let mut opts = neotales.keepass.WriteOptions.default()  // AES-256-CBC, Argon2id, ChaCha20 inner, gzip
opts.outer_cipher = .ChaCha20
opts.compression = .None
let bytes = neotales.keepass.KeePassDb.save_bytes_with_options(db, creds, opts)?
```

Secure defaults are Argon2id (64 MiB, 3 iterations, 2 lanes). For
tests/fixtures, `WriteOptions.for_tests()` uses deliberately cheap
parameters — never for real vaults.

### Limits for hostile input

```blood
let limits = neotales.keepass.Limits.strict()  // 64 MiB Argon2 ceiling, 100 iterations, ...
let db = neotales.keepass.KeePassDb.open_bytes_with_limits(untrusted_bytes, creds, limits)?
// Legacy vaults only when you mean it:
let legacy: neotales.keepass.Limits = neotales.keepass.Limits { allow_kdbx3: true, ..neotales.keepass.Limits.default() }
```

### OTP

```blood
let uri = neotales.keepass.parse_otp_uri(
    "otpauth://totp/Issuer:alice?secret=GEZDGNBVGY3TQOJQGEZDGNBVGY3TQOJQ&issuer=Issuer&digits=6")?
let code = neotales.keepass.OtpUri.generate_code(uri, now_unix_seconds)?
let uri_text = neotales.keepass.OtpUri.to_uri_string(uri)

// One-shot forms:
let totp_code = neotales.keepass.totp(secret_bytes, now_unix_seconds, 30u64, 6u32, .Sha1)?
let hotp_code = neotales.keepass.hotp(secret_bytes, counter, 6u32, .Sha1)?
```

## Layout

- `src/error.blood` — `KeepassError` and redacted `describe()`.
- `src/limits.blood` — resource `Limits`.
- `src/credentials.blood` — `KeyFile` parsing, `Credentials`, composite key.
- `src/crypto.blood` — KDFs, KDBX 4 key schedule, outer ciphers,
  `InnerStream` (ChaCha20/Salsa20), Salsa20/20 block function.
- `src/wire.blood` — VariantDictionary, outer/inner headers, KDF
  dictionaries, HMAC/hashed block streams, compression helpers.
- `src/model.blood` — `Uuid`, `Field`, `Attachment`, `Times`,
  `Entry`, `Group`, `Meta`, `KeePassDb`.
- `src/xml.blood` — generic XML parser/serializer plus KeePass XML
  interpretation (KDBX 3 ISO times and KDBX 4 base64 times).
- `src/path.blood` — path lookup and CRUD.
- `src/otp.blood` — HOTP/TOTP and `otpauth://` URIs.
- `src/file.blood` — `WriteOptions`, `KeePassDb.open_*` / `save_*`
  for KDBX 4 and legacy KDBX 3.1.
- `src/keepass_tests.blood` — KATs (RFC 4226/6238, Salsa20, AES-KDF
  via OpenSSL), wire/tamper tests, round-trips for every
  cipher/compression combination, key-file forms, limits, and file IO.

## Verification

```sh
blood test lib/keepass/
blood check
blood lint lib/keepass/
```
