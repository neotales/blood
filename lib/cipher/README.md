# cipher

Pure-Blood AES (FIPS 197), AES-CBC with PKCS#7 padding and AES-CTR
(NIST SP 800-38A), and PBKDF2-HMAC-SHA256/SHA512 (RFC 8018) for
`neotales/blood`. No dependencies beyond Blood `std` (`std.crypto` HMAC).

> **Pre-alpha, unaudited.** Blood is pre-1.0 with no backward
> compatibility guarantees, and its crypto is unaudited. Do not use in
> production.

## API

- `Aes128` / `Aes256` — block ciphers: `new(key)`, `encrypt_block`,
  `decrypt_block`, `wipe` (zeroes expanded round keys).
- `aes128_cbc_encrypt` / `aes128_cbc_decrypt` / `aes256_cbc_encrypt` /
  `aes256_cbc_decrypt` — CBC with PKCS#7 padding; decrypt validates
  padding over all 16 final-block bytes.
- `aes128_ctr_apply` / `aes256_ctr_apply` — CTR with a big-endian
  128-bit counter (RFC 3686 / OpenSSH `aes*-ctr`); apply encrypts and
  decrypts. The counter wraps modulo 2^128.
- `pbkdf2_hmac_sha256` / `pbkdf2_hmac_sha512` — PBKDF2 key derivation.

All failures return `CipherError` (`InvalidKeyLength`,
`InvalidIvLength`, `InvalidBlockLength`, `InvalidPadding`,
`InvalidIterations`, `InvalidOutputLength`).

## Tests

Official vectors: FIPS 197 Appendix C.1/C.3, NIST SP 800-38A
F.2.1/F.2.5 (CBC, padding block excluded) and F.5.1/F.5.5 (CTR),
RFC 7914 PBKDF2-HMAC-SHA256.

```sh
blood test
blood check
blood lint
```

## License

MIT (see repository `LICENSE.md`).
