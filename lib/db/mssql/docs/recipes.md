# neotales.db.mssql recipes

Back to the [README](../README.md). See also the [reference](reference.md). The standalone client is `neotales.mssql`.

## Provide the service

```blood
let cfg = neotales.mssql.MssqlConfig
    .for_database("sa", "127.0.0.1", 1433u64, "master")
    .with_password("BloodTest123!")
provide { std.sys.Host, neotales.db.mssql.Db.Mssql(cfg) } {
    assert neotales.db.Db.dialect() == .Mssql
    assert neotales.db.mssql.dialect() == .Mssql
    let created = neotales.db.Db.execute("CREATE TABLE t (id INT PRIMARY KEY, name NVARCHAR(100) NULL)", [])?
    let inserted = neotales.db.Db.execute(
        "INSERT INTO t (id, name) VALUES (@p1, @p2)",
        [neotales.db.Value.int(1i64), neotales.db.Value.text("widget")],
    )?
    assert inserted.rows_affected == 1u64
    let rows = neotales.db.Db.query("SELECT name FROM t WHERE id = @p1", [
        neotales.db.Value.int(1i64),
    ])?
    assert rows.rows[0u64].clone().get_str("name")? == "widget"
}
```

The layer holds one connection and serializes statements. On (re)connect it normalizes the session (`SET IMPLICIT_TRANSACTIONS OFF; SET NOCOUNT OFF; SET TRANSACTION ISOLATION LEVEL READ COMMITTED;`, exported as `SESSION_NORMALIZATION_SQL`) and verifies the normalization took effect (`SESSION_OPTIONS_VERIFY_SQL` checks the session options bits) before serving statements. A connection left poisoned, closed, in a transaction, or with failed session options is discarded and reopened on the next statement.

## Build statements with the aliases

```blood
provide { std.sys.Host, neotales.db.mssql.Db.Mssql(cfg) } {
    let inserted = neotales.db.mssql.insert_builder("t", ["id", "name"])
        .row([neotales.db.Value.int(2i64), neotales.db.Value.text("gadget")])
        .build()?
    neotales.db.execute_compiled(inserted)?

    let updated = neotales.db.mssql.update_builder("t")
        .set("name", neotales.db.Value.text("gadget2"))
        .where_eq("id", neotales.db.Value.int(2i64))
        .build()?
    neotales.db.execute_compiled(updated)?

    let found = neotales.db.query_compiled(
        neotales.db.mssql.select_builder("t").where_eq("id", neotales.db.Value.int(2i64)).build()?)?
    let deleted = neotales.db.mssql.delete_builder("t")
        .where_eq("id", neotales.db.Value.int(2i64))
        .build()?
    neotales.db.execute_compiled(deleted)?
}
```

`validate_statement(sql, params)` checks that the parameter count matches the `@pN` placeholders before anything is sent, and `validate_params(params)` checks each value.

## Parse a URL

```blood
let cfg = neotales.db.mssql.config_from_url(
    "mssql://sa:BloodTest123!@127.0.0.1:1433/master?encrypt=off")?
provide { std.sys.Host, neotales.db.mssql.Db.Mssql(cfg) } {
    let rows = neotales.db.Db.query("SELECT 1 AS one", [])?
    assert rows.rows[0u64].clone().get_i64("one")? == 1i64
}
```

URL failures map onto `DbError`. Plaintext authentication to a non-loopback host requires the config opt-in `with_allow_remote_plaintext(true)` (or `allow_remote_plaintext=true` in the URL); `encrypt=on` and `encrypt=strict` fail closed because no TLS transport is wired in.

## Convert values, rows, and errors explicitly

```blood
let sent = neotales.db.mssql.to_tds_value(neotales.db.Value.int(1i64))
let back = neotales.db.mssql.from_tds_value(sent)
let params = neotales.db.mssql.params_to_tds([neotales.db.Value.text("widget")])
let result = neotales.db.mssql.to_db_result(mssql_result)
let err = neotales.db.mssql.to_db_error(mssql_error)
```

Conversions move payloads instead of cloning them. `error_poisons_connection(err)` reports whether an `MssqlError` means the underlying connection must be discarded, and `is_connection_error_number` and `is_constraint_violation_number` classify raw SQL Server error numbers. SQL Server legitimately returns duplicate column names (for example `SELECT a.id, b.id`): the adapter builds rows directly without `Row.try_new`, and the `Row` getters then fail closed with `TypeMismatch` on an ambiguous lookup.

## Apply migrations

```blood
provide { std.sys.Host, neotales.db.mssql.Db.Mssql(cfg) } {
    let runner = neotales.db.mssql.migration_runner()
    runner.ensure_table()?
    runner.apply_all(migrations)?
    runner.rollback(migrations, 1u64)?
}
```

`neotales.db.mssql.migration_table_sql()` returns the SQL Server ledger DDL. Migration scripts containing `GO` batch separators are split for this dialect before execution.

## Transactions: use the client directly

This layer is autocommit and offers no transaction API. A statement that leaves a transaction open gets its connection discarded (rolling the transaction back on close). For explicit transactions, hold a `neotales.mssql.MssqlConnection` yourself and use its `begin`, `commit`, and `rollback`; see the `neotales.mssql` recipes.
