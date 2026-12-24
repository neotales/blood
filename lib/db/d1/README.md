# neotales.db.d1

The `neotales.db` adapter for Cloudflare D1: a thin layer that
sits on top of the standalone `neotales.d1` client/codec package
and the shared `neotales.db` API. It converts values, rows,
results, and errors between the two type systems and provides
the `Db.D1` / `Db.D1WithTransport` provider layers, so D1 speaks
`Dialect.D1` (`?` placeholders, `"ident"` quoting, `RETURNING`
supported) through the same fluent query builders, schema
builder, and migration runner as every other `neotales.db`
provider.

For the raw HTTP client, wire codec, session/bookmark semantics,
and TLS/transport caveats, see the `neotales.d1` package README.

## Install

```blood
Package {
    name: "neotales.db.d1"
    deps: [
        Dep { name: "neotales.db" },
        Dep { name: "neotales.d1" }
    ]
}
```

## Conversions

Conversions between the two type systems are variant-for-variant
(no coercion at this layer), in borrowing and owned (`into_*`)
forms — the owned forms move `Text`/`Blob` payloads with no
copy, and the layer hot paths use them on freshly decoded
results:

- `db_value_to_d1(v)` / `d1_value_to_db(v)` — `Value` ↔ `D1Value`
  for every variant; `into_d1_value` / `into_db_value` twins;
  `db_params_to_d1` / `d1_params_to_db` (and `into_*_params`) for
  parameter lists, and `statement_from_compiled(compiled)` /
  `into_d1_statement` / `statements_from_compiled` to turn
  `neotales.db.CompiledQuery`s into `neotales.d1.D1Statement`s.
- `d1_row_to_db(row)` / `db_row_to_d1(row)` and
  `d1_rows_to_db(rows)` — the legacy unchecked forms (mirroring
  `Row.new`). `try_d1_row_to_db` / `try_db_row_to_d1` /
  `try_into_db_row` additionally enforce the `Row.try_new`
  contract (equal slice lengths, no duplicate column names);
  the layer `query` paths use the validating owned form, so a
  malformed server row fails with `TypeMismatch` instead of
  silently returning a first match.
- `d1_query_result_to_db(result)` / `d1_raw_result_to_db(result)`
  → `QueryResult` (plus `into_*` and `try_into_db_query_result`
  twins). `rows_affected` is `meta.changes` when the statement
  changed rows, otherwise the returned row count (so a plain
  `SELECT` reports its row count, matching
  `QueryResult.from_rows`).
- `validate_value(v)` / `validate_params(params)` — rejects, with
  `TypeMismatch` before dispatch, integers outside the
  JavaScript safe range (`±9007199254740991`, which Cloudflare's
  JSON runtime would silently round) and non-finite floats
  (`NaN`/`±Infinity`). The `Db` layers run this check; the raw
  conversion helpers do not.
- `migration_table_sql()` — the D1 `_neotales_migrations` DDL
  (`neotales.db.migration_table_sql(.D1)`).
- `dialect()`, `migration_runner()`, and the `select_builder` /
  `insert_builder` / `update_builder` / `delete_builder`
  starters mirror the sibling adapters.

### Wire round-trip coercions

Conversion between `Value` and `D1Value` is lossless, but a
round trip through D1/SQLite JSON is not. Pinned by tests:

- `Value.Bool(b)` stores as integer `1`/`0` and reads back as
  `Value.Int(1)`/`Value.Int(0)` — `row.get_bool(...)` then fails
  with `TypeMismatch`, `row.get_i64(...)` returns `1`/`0`.
- `Value.Blob([])` (empty) encodes as JSON `[]`, which decodes
  as `Value.Text("[]")`: `get_blob(...)` fails with
  `TypeMismatch`. Non-empty blobs round-trip (byte arrays).
  Non-empty JSON integer arrays whose elements are all in
  `0..=255` decode as `Blob`, colliding with JSON-array text.
- An integral `Value.Float(1.0)`/`-0.0` is accepted as a
  parameter, but a server whose JSON runtime serializes it as
  integer `1` returns `Value.Int(1)`: `get_f64(...)` then fails
  with `TypeMismatch`. Use non-integral floats (or read with
  `get_i64`) where the round trip matters.
- `Value.Int` outside `±9007199254740991` and non-finite
  `Value.Float` never reach the wire through the layers: they
  fail locally with `TypeMismatch` (see `validate_value`).

## Errors & redaction

`d1_error_to_db(err)` — `D1Error` → `DbError`: `Auth` becomes
`Connection` and `Protocol` becomes `Query` (the `neotales.db`
taxonomy has neither); every other variant keeps its kind.

Server message text is never forwarded verbatim: a Cloudflare
API error collapses to `"d1 api error <code>"`, because server
text can embed parameter values (duplicate-key detail), table
and constraint names, or an echoed credential. When the server
text reports a missing table, only the secret-free marker
`"no such table: <ident>"` is preserved — that is exactly what
`neotales.db.is_missing_table_error` recognizes, so
`MigrationRunner` still reads an absent ledger as empty.

The layers use the token-aware `d1_error_to_db_with_token`, which
additionally scrubs the configured API token from the message —
raw, percent-encoded in any hex case (including lowercase
`%2f` echoes that the `neotales.d1` client scrubber misses), and
in `Bearer <token>` runs (`scrub_token`). Messages therefore
never carry the API token.

## `Db.D1` layer

```blood
let cfg = neotales.d1.D1Config.new("account-id", "database-id", "api-token")
    .with_endpoint("http://127.0.0.1:8787/client/v4")

provide { std.sys.Host, neotales.db.d1.Db.D1(cfg) } {
    assert neotales.db.Db.dialect() == .D1
    let runner = neotales.db.MigrationRunner.new(.D1)
    runner.apply_all(migrations)?
}
```

`Db.D1(cfg)` dials the config endpoint per statement over plain
TCP (`std.sys.Net`) and **validates eagerly at layer
construction**: an invalid config (bad ids, empty token,
`timeout_ms == 0`, unparseable endpoint) fails when the `provide`
is entered, and an `https://` endpoint fails closed with
`Connection` at construction too — Blood has no TLS transport
yet, so the token must never be sent in plaintext to a TLS
endpoint (see the `neotales.d1` README). Point it at an
`http://` endpoint — a local emulator or a TLS-terminating
proxy, IP literals only (no DNS resolution: `http://localhost`
fails; use `127.0.0.1`) — or use `Db.D1WithTransport`.

The endpoint's `timeout_ms` is enforced on connect and bounds
the total non-blocking send/read waiting as a poll budget
(`timeout_ms * 1000` polls in `neotales.d1`): a stalled peer
burns CPU polling until the budget is spent, then fails with
`Connection`. The budget approximates wall-clock time; it is
not a deadline timer.

The layer holds one shared client behind a mutex: statements
serialize for up to `timeout_ms` each, and the session bookmark
carries across calls. That ordering is intentional for
read-your-writes consistency, but do not share one `Db.D1` layer
concurrently across tenants that need bookmark isolation — a
bookmark learned from one tenant's traffic is sent with the
next tenant's reads.

`Db.D1WithTransport(cfg)` is the same wiring over the provided
`neotales.d1.D1Transport`, for socket-free wiring tests:

```blood
provide {
    neotales.d1.D1Transport.Fixture([neotales.d1.D1HttpResponse.json(200u64, body)]),
    neotales.db.d1.Db.D1WithTransport(cfg),
} {
    let result = neotales.db.Db.query("SELECT * FROM t", [])?
}
```

Construction still validates `cfg` eagerly. An `https://`
endpoint is accepted here because the transport owns the wire —
safe with `D1Transport.Fixture` or a TLS-capable transport. For
TCP, always pair it with `neotales.d1.D1Transport.TcpForConfig(address, cfg)`,
which applies `cfg.timeout_ms` and refuses `https://` configs
before dialing. Never pair an `https://` config with bare
`neotales.d1.D1Transport.Tcp(address)`: that layer cannot see
the config's scheme, uses the default 30 s timeout, and would
send `Authorization: Bearer <token>` in plaintext.

`execute` discards `RETURNING` rows (per the `Db` service
contract) and reports `meta.changes` as `rows_affected`; use
`query` when you need the rows back.

## Statements, scripts, and batches

Both layers send statements through the D1 batch endpoint, so
every entry of a response's `result[]` is accounted for — a
multi-result response to a single statement is a clean
`Query` error, never a silent truncation of `result[1..]`:

- `query` is single-statement: multi-statement SQL (top-level
  semicolons) is rejected before dispatch with `Query`.
- `execute` accepts a script: it is split at top-level
  semicolons (literals, quoted identifiers, and comments do not
  split; a `CREATE TRIGGER ... BEGIN ... END;` body is kept
  whole), `?` parameters are distributed across the pieces in
  order, and `rows_affected` sums `meta.changes` across all of
  them. This is what `MigrationRunner` `up_sql`/`down_sql`
  scripts rely on.
- `split_statements(sql)`, `placeholder_count(sql)`, and
  `split_d1_statement(stmt)` expose the same lexical splitting.

Standalone-client wrappers mirror the other adapters:
`client_for(cfg)` (validates; accepts `https://` for transport
use), `plain_client_for(cfg)` (refuses `https://`), `execute_with`
/ `query_with` over the provided transport, `execute_with_tcp` /
`query_with_tcp` over live TCP, and `execute_batch(client,
statements)` / `execute_batch_tcp(client, statements)` running
compiled queries as one batch — one `QueryResult` per compiled
statement, with a script's changes summed into its result.

## Fluent builders & migrations

```blood
provide { std.sys.Host, neotales.db.d1.Db.D1(cfg) } {
    // DDL from the schema builder.
    let plan = neotales.db.SchemaBuilder.new()
        .create_table(neotales.db.TableBuilder.new("items").id().text("name").integer("qty"))
        .build()
    for stmt in plan.statements(.D1)? {
        neotales.db.Db.execute(stmt, [])?
    }

    // INSERT ... RETURNING through query_compiled.
    let ins = neotales.db.insert_into(.D1, "items", ["name", "qty"])
        .row([neotales.db.Value.text("widget"), neotales.db.Value.int(3i64)])
        .returning(["id", "name"])
        .build()?
    let inserted = neotales.db.query_compiled(ins)?
    assert inserted.rows[0].clone().get_str("name")? == "widget"

    // SELECT / UPDATE / DELETE builders compile for Dialect.D1 too.
    let sel = neotales.db.select(.D1, "items").where_eq("id", neotales.db.Value.int(1i64)).build()?
    let rows = neotales.db.query_compiled(sel)?
    let upd = neotales.db.update(.D1, "items").set("qty", neotales.db.Value.int(4i64)).where_eq("id", neotales.db.Value.int(1i64)).build()?
    neotales.db.execute_compiled(upd)?
    let del = neotales.db.delete_from(.D1, "items").where_eq("id", neotales.db.Value.int(1i64)).build()?
    neotales.db.execute_compiled(del)?

    // Migrations: MigrationRunner.new(.D1) against Db.D1.
    let runner = neotales.db.MigrationRunner.new(.D1)
    runner.apply_all([migration])?
}
```

There is no `TxDb` layer: D1 REST v4 is stateless HTTP with no
interactive multi-request transactions. `execute_batch` is the
atomic unit on the server side.

## Testing

```sh
blood test lib/db/d1
```

Unit tests (`src/db_d1_tests.blood`) cover every conversion
(`Value`, `Row` including the `try_*` shape checks,
`QueryResult`, `DbError` redaction including lowercase
percent-encoded token echoes and the missing-table marker),
SQL splitting/placeholder counting, `Db.D1WithTransport` wiring
over `D1Transport.Fixture` (asserting `D1Transport.recorded()`:
path, `Authorization`, `x-d1-bookmark` advancement, batch body
shape), multi-result surfacing (query rejection, execute
aggregation, `execute_batch`), eager config validation
(`https://` refusal for `Db.D1`, invalid token/`timeout_ms`),
the pinned wire coercions (empty `Blob`, integral `Float`,
`Bool`, out-of-range `Int`, non-finite `Float`), HTTP status
error mapping (403/404/429/5xx, malformed JSON, bookmark
injection), the fluent builders compiled for `Dialect.D1`,
`SchemaBuilder` DDL, and `MigrationRunner.new(.D1)` against a
fixture transport — including `MigrationRunner.plan` reading a
missing ledger as empty. Live tests
(`src/db_d1_live_tests.blood`) run the same flows against a
local `127.0.0.1:0` HTTP/1.1 D1 emulator backed by
`neotales.db.sqlite` (a test dependency): `provide { Db.D1(cfg) }`
with `SchemaBuilder` DDL, parameterized CRUD across every value
type via the fluent builders (including `RETURNING` and the
pinned `Bool(false)`/empty-`Blob` coercions), auth/SQL/
constraint error mapping, `MigrationRunner.new(.D1)` over
multi-statement scripts (the emulator splits scripts into
per-piece `result[]` entries and runs multi-piece requests
atomically), and the `D1Transport.TcpForConfig` +
`Db.D1WithTransport` path — plus `TcpForConfig` refusing an
`https://` config before dialing.
