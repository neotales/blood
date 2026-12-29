# neotales.ldap

Pure-Blood LDAPv3 client: a strict, bounded BER codec (RFC 4511), RFC 4515 search filters, RFC 4514/RFC 4515 escaping, simple bind, and search — over plaintext TCP, LDAPS, or StartTLS (TLS 1.3 via `tls.Tls`).

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/ldap --name neotales.ldap
```

The plaintext `LdapClient` needs only `std.sys.Host` (Net, Clock, Dns): it deliberately does not `need { tls.Tls }`, so plaintext callers are unchanged. For LDAPS/StartTLS, additionally provide a `tls.Tls` backend (for example `tls.Unaudited` in tests) and use `LdapTlsClient`. Blood's TLS stack is pre-alpha and unaudited; do not use it in production. The package is pure Blood — zero FFI.

## What you can do

**Bind and search in plaintext.** 🔌 `bind_simple` builds the `BindRequest` in a volatile-zeroed buffer and verifies the response; `search` streams `SearchResultEntry` messages until `SearchResultDone` (which must carry `resultCode == 0`).

```blood
provide { std.sys.Host } {
    let cfg = neotales.ldap.LdapConfig.new()
        .with_host("127.0.0.1")
        .with_port(389u16)
    let client = neotales.ldap.LdapClient.connect(cfg)?
    client.bind_simple(
        "cn=alice,dc=example,dc=test",
        "s3cret-bind-pw",
    )?
    let opts = neotales.ldap.SearchOptions.new()
        .with_base_dn("dc=example,dc=test")
        .with_filter("(uid=${neotales.ldap.escape_filter_value(\"alice\")})")
        .with_attributes(["cn", "mail"])
    let entries = client.search(opts)?
    assert entries[0u64].get("cn") == .Some("Alice A")
    client.unbind_and_close()
}
```

**Escape values safely.** 🛡️ `escape_filter_value` (RFC 4515) escapes `\`, `*`, `(`, `)`, NUL and control bytes as `\XX`; `escape_dn_value` (RFC 4514 §2.4) escapes leading space/`#`, trailing space, and `",+;,<>\\`. `LdapEntry.get`/`get_all` look attributes up case-insensitively, and `LdapConfig`'s `Show`/`describe` never print the bind password.

**Upgrade with StartTLS or dial LDAPS directly.** 🔐 `connect_starttls_with_roots` sends the plaintext `ExtendedRequest` for OID `1.3.6.1.4.1.1466.20037`, requires `resultCode == 0` and an empty pre-TLS inbox, then upgrades the same socket to TLS 1.3. `connect_ldaps_with_roots` speaks TLS 1.3 immediately (port 636 by convention). Both return the linear `LdapTlsClient`; `close` sends `UnbindRequest` plus `close_notify` on a clean connection.

```blood
provide { std.sys.Host, tls.Unaudited } {
    let client = neotales.ldap.LdapTlsClient.connect_ldaps_with_roots(
        cfg.with_port(636u16),
        roots,
        server_name,
        seed,
        now,
    )?
    client.bind_simple("cn=alice,dc=example,dc=test", "s3cret-bind-pw")?
    let entries = client.search(opts)?
    client.close()
}
```

**Work at the wire level.** 🧵 The BER codec (`ber.blood`) encodes/decodes universal, application and context-specific tags with definite lengths only — indefinite length is rejected, messages are capped at `MAX_LDAP_MESSAGE_BYTES` (16 MiB), and nesting at `MAX_BER_DEPTH` (32). `parse_search_filter`/`encode_search_filter`/`decode_search_filter` round-trip RFC 4515 filters (`=`, `*`, `&`, `|`, `!`, `>=`, `<=`, `~=`, `\XX` escapes); extensible (`:=`) filters are rejected.

## Licence

[MIT](../../LICENSE.md)
