# neotales.xmldsig

Strict XML parsing (no DTDs, ever), Exclusive XML Canonicalization 1.0, and enveloped XMLDSig signing/verification with structural XML Signature Wrapping (XSW) guards, for Blood.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.5 --path lib/xmldsig --name neotales.xmldsig
```

## What you can do

**Parse untrusted XML safely.** 🛡️ `parse_xml` is a bounded XML 1.0 parser hardened for attacker-controlled input: `<!DOCTYPE`, `<!ENTITY`, `<!ATTLIST`, `<!ELEMENT`, and `<!NOTATION` are rejected unconditionally (there is no entity expansion and therefore no XXE surface), only the five predefined entities and valid numeric character references are decoded, and size/depth/node/attribute caps (`MAX_XML_BYTES` = 4 MiB, `MAX_XML_DEPTH` = 64, `MAX_XML_NODES` = 65536, `MAX_ATTRS_PER_ELEM` = 256) bound the work. Duplicate attributes are rejected by expanded `(namespace_uri, local_name)`, mismatched tags and trailing content after the root element are errors, and prefixes must be declared.

```blood
pub fn root_name(xml: str) -> str fails { neotales.xmldsig.XmlDsigError } {
    neotales.xmldsig.parse_xml(xml)?.local_name.clone()
}
```

**Canonicalize exclusively.** 📏 `canonicalize_exc_c14n` implements Exclusive XML Canonicalization 1.0 without Comments (`http://www.w3.org/2001/10/xml-exc-c14n#`): comments stripped, CDATA expanded to escaped text, empty elements always rendered `<foo></foo>`, namespace declarations rendered only when visibly utilized or named in an InclusiveNamespaces PrefixList (`#default` selects the default namespace), namespaces sorted by prefix, attributes sorted by `(namespace_uri, local_name)`.

```blood
pub fn canonical(xml: str) -> str fails { neotales.xmldsig.XmlDsigError } {
    neotales.xmldsig.canonicalize_exc_c14n(neotales.xmldsig.XmlNode.Element(neotales.xmldsig.parse_xml(xml)?), [], [], false)?
}
```

**Sign enveloped.** 🔏 `sign_enveloped` digests the unique element carrying the target `ID`, builds the `SignedInfo` (enveloped-signature + exc-c14n transforms), signs its canonical form, and inserts `<ds:Signature>` as a child of the target — embedding `<ds:X509Certificate>` when a certificate is supplied. ECDSA signatures are converted from DER to the fixed-width `r || s` form XMLDSig requires (`neotales.crypto.ecdsa_sig_der_to_raw`).

```blood
pub fn sign_assertion(xml: str, key: neotales.x509.PrivateKey) -> str fails { neotales.xmldsig.XmlDsigError } {
    neotales.xmldsig.sign_enveloped(xml, "a1", key, .None, .EcdsaSha256, .Sha256)?
}
```

**Verify without the wrapping attacks.** 🔒 `verify_enveloped` / `verify_enveloped_with_cert` reject documents with DTDs, any repeated `ID` value anywhere, anything other than exactly one `Signature` with exactly one plain `#id` reference, a `Signature` that is not a direct child of the referenced element, unapproved transforms (XSLT and inclusive c14n included), and SHA-1. The reference digest is compared in constant time and the signature is checked over the canonicalized `SignedInfo`. Success returns a `VerifiedXml` whose `verified_xml` is *only* the verified subtree — unsigned siblings are never handed to the caller.

```blood
pub fn checked_assertion(xml: str, key: neotales.x509.PublicKey) -> neotales.xmldsig.VerifiedXml fails { neotales.xmldsig.XmlDsigError } {
    neotales.xmldsig.verify_enveloped(xml, key)?
}
```

**Algorithms.** 🔑 Signature methods: `EcdsaSha256`, `EcdsaSha384`, `Ed25519`, `RsaSha256` — each must match the key's algorithm. Ed25519 emits the RFC 9231 URI `http://www.w3.org/2021/04/xmldsig-more#eddsa-ed25519` and also accepts the legacy XMLDSig 1.1 URI when verifying. Digest methods: `Sha256`, `Sha384`. SHA-1 is rejected everywhere.

**Certificates.** 📜 With `verify_enveloped_with_cert`, an embedded `<ds:X509Certificate>` must fingerprint-match the trusted certificate (constant-time comparison), so a signature by another key cannot hide behind a trusted-looking `KeyInfo`.

## Notes

The manifest declares `caps: [.Random]` on both runtime dependencies. Signing and verifying themselves need no randomness (`PrivateKey.sign`/`PublicKey.verify` are effect-free and the ECDSA conversions are deterministic); the caps keep the workspace capability graph consistent — every incoming edge to `neotales.crypto` declares `[.Random]`, and `neotales.x509`'s own edge to `neotales.crypto` requires incoming edges to `neotales.x509` to cover it transitively (`eng/check-dep-caps.vts`).

Like the rest of Blood's crypto stack, this package is pre-alpha and unaudited; do not use it in production.

## Licence

[MIT](../../LICENSE.md)
