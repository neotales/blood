# Cross-Compiling Blood (`v0.0.19`) from Linux

Empirically verified findings and patterns for building Blood executables for
`linux-amd64`, `linux-arm64`, `macos-arm64`, `macos-amd64`, `windows-amd64`, and
`windows-arm64` from a single Linux (`ubuntu-24.04`) build host, paired with
compiler-free native E2E test runners on each target OS.

## 1. CPU ISA Baseline (`BLOOD_CPU=generic`)

Without `BLOOD_CPU=generic`, Blood `v0.0.19` bakes host-aggressive target CPUs
into emitted LLVM IR function attributes (`#0`) and `MANIFEST.txt`:

| Target | Default IR CPU / features | Risk on older hardware/VMs |
| --- | --- | --- |
| `x86_64-*` | `target-cpu=x86-64-v3` (AVX2) | `SIGILL` on pre-Haswell CPUs and older Intel Macs |
| `aarch64-unknown-linux-gnu` | `+v8.2a,+dotprod,+lse` | `SIGILL` on ARMv8.0 cores |
| `aarch64-apple-darwin` | `target-cpu=apple-m1` | Non-generic CPU attribute |
| `aarch64-pc-windows-msvc` | `-march=armv8-a+lse+crypto` | Non-generic CPU attribute |

**Rule:** Always set `BLOOD_CPU=generic` for portable release builds across all
six targets. Passing `-O2`/`-O3` to `clang -c` later does **not** override
`target-cpu` attributes already baked into emitted `.ll` shards.

## 2. Preserving `MANIFEST.txt` Flags and FFI (`native-src:`) Safety

`blood build <entry> --emit ir --target <triple> -o <dir>` writes numbered
`.ll` shards plus `MANIFEST.txt` (containing `cflags:`, `target:`, and any
`native-src:` C FFI entries) and `bootstrap.sh` / `bootstrap.ps1`.

- **Preserve `cflags:` from `MANIFEST.txt`** (`-O3`, `-ffp-contract=off`,
  `-ffunction-sections`, `-fdata-sections`, `-Werror=frame-larger-than`,
  `-fms-runtime-lib=dll` on Windows).
- **Fail closed on `native-src:`:** Packages with C FFI (for example
  `neotales.docker` with `c/uds_unix.c` / `c/uds_stub.c`) emit `native-src:`
  entries in `MANIFEST.txt`. Any manual IR compile/link script that only globs
  `*.ll` will silently skip C sources and fail at link time with unresolved
  symbols. Explicitly check `MANIFEST.txt` for `^native-src:` and fail fast
  unless cross-C compilation is wired for that target.

## 3. `0021-rt.ll` Missing Data Layout Warning

On Unix targets (`linux-*`, `macos-*`), Blood `v0.0.19` emits `0021-rt.ll`
without `target datalayout` or `target triple`, while the other shards carry
the target's full datalayout. On Windows targets (`*-pc-windows-msvc`),
`0021-rt.ll` includes both.

When running `llvm-link`, `0021-rt.ll` inherits the first input module's data
layout and emits:

```text
warning: Linking two modules of different data layouts: '.../0021-rt.ll' is '' whereas 'llvm-link' is '...'
```

**Rule:** Always pass `0000-*.ll` (a shard with a populated `target datalayout`)
first to `llvm-link` rather than relying on arbitrary glob order, and verify all
non-empty `target datalayout` lines across shards agree.

## 4. Target-by-Target Linking on Linux

### Linux (`x86_64-unknown-linux-gnu`, `aarch64-unknown-linux-gnu`)

- **Pitfall:** Native linking on Ubuntu 24.04 pulls in `GLIBC_2.34` and
  `GLIBC_ABI_DT_RELR` (requiring glibc `>= 2.36`, breaking Ubuntu 22.04, RHEL 9,
  and Debian 11). Meanwhile, unpinned `zig cc -target aarch64-linux-gnu`
  defaults to non-PIE, unstripped binaries with a different glibc floor.
- **Pattern:** Compile shards in parallel with `clang -c` (with `-fPIC`) and
  link **both** `linux-amd64` and `linux-arm64` via Zig with an explicit glibc
  floor and PIE/strip flags:
  ```sh
  zig cc -target x86_64-linux-gnu.2.28 -fPIC -pie -s ...
  zig cc -target aarch64-linux-gnu.2.28 -fPIC -pie -s ...
  ```
- **Verification:** Check `readelf --version-info <bin>` to assert no
  `GLIBC_ABI_DT_RELR` and no `GLIBC_` symbol above the chosen floor (`2.28` or
  `2.31`; note `getentropy` requires `>= 2.25`).

### Linux musl / Alpine Docker Containers (`x86_64-linux-musl`, `aarch64-linux-musl`)

- **Why:** Alpine Linux containers (and minimal, scratch, and distroless
  images) use `musl` rather than `glibc`, so glibc-linked binaries fail to
  start on Alpine (`not found`, missing `ld-linux-*.so`).
- **Pattern:** Emit IR with `BLOOD_CPU=generic`, compile shards with
  `clang -c` (or `zig cc -target {x86_64,aarch64}-linux-musl -c`), and link
  static musl binaries using Zig's bundled musl libc:
  ```sh
  zig cc -target x86_64-linux-musl -static -s ...
  zig cc -target aarch64-linux-musl -static -s ...
  ```
- **Note:** Static musl binaries run directly in `alpine:*` (and `scratch`)
  Docker containers without installing `gcompat` or `libc6-compat`, and also
  work across arbitrary Linux distros regardless of host glibc version.
- **Verification:** Run `file <bin>` and `readelf -l <bin>` to confirm
  `statically linked` and no `INTERP` or glibc dynamic dependency, plus a
  quick smoke run in `alpine:latest`
  (`docker run --rm -v ... alpine:latest /bin/app`).
- **Caveat:** If `MANIFEST.txt` contains `native-src:` C FFI entries, compile
  those C sources with the same
  `zig cc -target {x86_64,aarch64}-linux-musl -c` toolchain so headers and
  symbols match musl rather than host glibc.

### macOS (`aarch64-apple-darwin`, `x86_64-apple-darwin`)

- **Pitfall 1 (Zig wrapper flags):** `blood build` passes `--`, `-mcpu=apple-m1`
  (hyphenated), and `--target=arm64-apple-macosx15.0` to `BLOOD_CC`. `zig cc`
  rejects `--` and expects underscore CPU names (`apple_m1`) and
  `-target aarch64-macos`.
- **Pitfall 2 (`x86_64-apple-darwin` cross-shard relocations):** Compiling
  sharded `.ll` files separately for `x86_64-apple-darwin` fails on both Linux
  `clang` and Apple `clang` with:
  ```text
  error: unsupported relocation with subtraction expression, symbol '_.fn_...' can not be undefined in a subtraction expression
  ```
- **Working pattern:** Emit IR (`blood build --emit ir`), merge all shards into
  one bitcode module with `llvm-link` (`0000-*.ll` first), compile once with
  `clang -c --target={arm64,x86_64}-apple-macosx14.0`, and link with
  `zig cc -target {aarch64,x86_64}-macos.14.0` using **Zig `>= 0.17.1`**
  (Zig `0.14.1` produced Mach-O `x86_64` binaries that crashed with
  `SIGSEGV addr=0x0` at runtime due to Mach-O TLV descriptor handling; Zig
  `0.17.1` fixes this).
- **Known `x86_64-apple-darwin` `std.sys.Fs.make_dir_all` quirk (`v0.0.19`):**
  Blood `v0.0.19` `std` calls `_stat` without `$INODE64` on `x86_64-apple-darwin`,
  which causes `std.sys.Fs.make_dir_all` / `std.test.TempDir.with_prefix` to fail
  on Intel macOS while file `read`/`write` and `arm64-apple-darwin` work normally.
  Pre-create work directories or guard `make_dir_all` on existing dirs until
  upstream fixes `$INODE64` on `x86_64-apple-darwin`.
- **Code signing:** Cross-linked `arm64` Mach-O binaries may have a linker
  ad-hoc signature while `x86_64` has none, and post-link `strip` invalidates
  Mach-O signatures. On Apple Silicon (`macos-15`), run
  `codesign --force --sign - <bin>` before executing CI E2E binaries. Ad-hoc
  signing satisfies CI execution only; public distribution still requires
  Developer ID signing + notarization if Gatekeeper trust is desired.

### Windows (`x86_64-pc-windows-msvc`, `aarch64-pc-windows-msvc`)

- **Pitfall:** Blood targets `*-pc-windows-msvc` (MSVC CRT), not MinGW
  (`windows-gnu`), so Zig's bundled MinGW sysroot is not a drop-in linker.
- **Working pattern:** Use `xwin` (`--accept-license --arch x86_64,aarch64 splat`)
  to fetch/cache the Windows SDK and MSVC CRT libraries on Linux, compile shards
  in parallel with `clang -c` (keeping `-fms-runtime-lib=dll`), and link with
  `lld-link` using the exact flags and import libraries from Blood's emitted
  `bootstrap.ps1`:
  ```sh
  lld-link /OUT:app.exe /Brepro /NODEFAULTLIB:libcmt /STACK:8388608 \
    /OPT:REF /OPT:SAFEICF /DEBUG:NONE \
    /LIBPATH:$XWIN/crt/lib/$ARCH \
    /LIBPATH:$XWIN/sdk/lib/um/$ARCH \
    /LIBPATH:$XWIN/sdk/lib/ucrt/$ARCH \
    @objects.rsp \
    kernel32.lib synchronization.lib bcrypt.lib ws2_32.lib \
    legacy_stdio_definitions.lib msvcrt.lib ucrt.lib vcruntime.lib
  ```
- **Verification & CRT policy:** Verify PE machine headers (`0x8664` for AMD64,
  `0xAA64` for ARM64) and inspect imports with
  `llvm-readobj --file-headers --coff-imports app.exe`. Note that hosted
  `windows-2025` runners pre-install the VC++ Redistributable, so a passing E2E
  run there does not prove clean-machine compatibility if `vcruntime140.dll` is
  dynamically imported.
- **Cross-device splat note:** If the `xwin` cache directory and `--output`
  directory are on different filesystems (e.g. root disk vs `/tmp` tmpfs), pass
  `--copy` to `xwin splat` to avoid `EXDEV` (`os error 18`).

## 5. Audited TLS & Crypto via `neotales.tls.awslc` / `neotales.crypto.awslc` (`v0.0.29`)

Blood `v0.0.29` ships opt-in AWS-LC backends (adapted here as
`neotales.tls.awslc` in `lib/tls/awslc/` and `neotales.crypto.awslc` in
`lib/crypto/awslc/`, both `version: "0.0.6"`), backed by the pinned,
symbol-prefixed (`anomaly_awslc_*` / `anomaly_argon2_*`) static archives from
[`neotales/awslc`](https://github.com/neotales/awslc) `v5.19.0-1`. The C shims
(`tls_shim.c`, `crypto_shim.c`, `crypto_asym_shim.c`) live in each package root
(not under `c/`), matching upstream, so the header-less `cc -c` loop over
`lib/**/c/*.c` in `.github/workflows/codeql.yml` never tries to compile them
without the AWS-LC headers. Both packages pin the exact same 11 archive
digests, so they share one `<pkg_cache>/native/<sha256>/` cache entry and link
cleanly into the same binary; Blood downloads only the archive for the target
being built and verifies its SHA-256 before unpacking.

```sh
blood pkg add github:neotales/blood@v0.0.6 --path lib/tls/awslc --name neotales.tls.awslc --allow-ffi --caps Fs,Random
blood pkg add github:neotales/blood@v0.0.6 --path lib/crypto/awslc --name neotales.crypto.awslc --allow-ffi --caps Random
```

```blood
provide { neotales.tls.awslc.Sys, neotales.tls.awslc.Live } { /* tls.Tls operations */ }
provide { neotales.crypto.awslc.Sys, neotales.crypto.awslc.Live } { /* crypto.Crypto operations */ }
```

There is no default TLS/Crypto layer and no silent fallback to the unaudited
pure-Blood implementations; FFI must be opted into explicitly
(`allow_ffi: true`) and both `Sys` and `Live` wired at an authorized root.
AWS-LC itself is an audited upstream library, but these Blood bindings and
shims remain unaudited and make no FIPS validation claim.

### The 11 `neotales/awslc@v5.19.0-1` targets

| `Ffi.archives` target | Release asset | Baseline / ABI |
| --- | --- | --- |
| `linux-x64` | `awslc-5.19.0-1-linux-x64.tar.gz` | glibc 2.35, baseline x86-64 (see caveat below) |
| `linux-arm64` | `awslc-5.19.0-1-linux-arm64.tar.gz` | glibc 2.35, aarch64 (see caveat below) |
| `x86_64-unknown-linux-musl` | `awslc-5.19.0-1-linux-x64-musl.tar.gz` | musl libc, baseline x86-64; built natively in Alpine 3.21 |
| `aarch64-unknown-linux-musl` | `awslc-5.19.0-1-linux-arm64-musl.tar.gz` | musl libc, aarch64; built natively in Alpine 3.21 |
| `macos-arm64` | `awslc-5.19.0-1-macos-arm64.tar.gz` | `MACOSX_DEPLOYMENT_TARGET=14.4` |
| `macos-x64` | `awslc-5.19.0-1-macos-x64.tar.gz` | `MACOSX_DEPLOYMENT_TARGET=14.4`, cross-compiled |
| `windows-x64` | `awslc-5.19.0-1-windows-x64.zip` | MSVC dynamic CRT (`/MD`) |
| `windows-arm64` | `awslc-5.19.0-1-windows-arm64.zip` | `arm64-pc-windows-msvc`, MSVC ARM64 SDK, `/MD`; new in `neotales/awslc` |
| `ios-arm64` | `awslc-5.19.0-1-ios-arm64.tar.gz` | `iphoneos` SDK, iOS 17.4 |
| `ios-sim-arm64` | `awslc-5.19.0-1-ios-arm64-sim.tar.gz` | `iphonesimulator` SDK, iOS 17.4 |
| `android-arm64` | `awslc-5.19.0-1-android-arm64.tar.gz` | Android NDK `arm64-v8a`, API 28 |

- **glibc 2.35 baseline caveat:** the `linux-x64` / `linux-arm64` archives are
  built on Ubuntu 22.04 against glibc 2.35, so binaries linking them require
  glibc `>= 2.35` at runtime. Prefer the musl archives (below) when targeting
  older or unknown glibc floors, or follow Section 4's explicit glibc-floor
  linking pattern for the Blood shards themselves and check for `GLIBC_*`
  symbols above the chosen floor.
- **Alpine / musl static builds:** the `x86_64-unknown-linux-musl` and
  `aarch64-unknown-linux-musl` archives are built natively inside Alpine 3.21
  and audited for glibc-only ABI symbols, so they link into the static musl
  binaries described in Section 4 (no `gcompat` / `libc6-compat`, runs in
  `alpine:*` and `scratch` images). Use `BLOOD_CPU=generic` plus a musl
  static link for portable Alpine/distroless builds.
- **`windows-arm64`:** cross-compiled with `clang-cl` targeting
  `arm64-pc-windows-msvc` (AWS-LC emits GAS-syntax assembly that `armasm64`
  cannot assemble), so compile the shim and shards with the MSVC ARM64 SDK
  (Section 4's `xwin` pattern with `--arch arm64`) and verify the PE machine
  header is `0xAA64`.
- **SHA-256 verification:** every archive in both `package.blood` manifests
  pins the exact digest published in `neotales/awslc` `v5.19.0-1`
  (`SHA256SUMS.txt`); Blood refuses to unpack a digest mismatch.

## 6. Prebuilt E2E Binaries & Compiler-Free Target Runners

`blood test` (`v0.0.19`) does not provide `--no-run` or `--target` to
cross-compile a standalone test runner binary.

**Recommended CI split:**

1. **Gate (`ubuntu-24.04`):** Run `blood check`, `blood lint`, and `blood test`.
2. **Parallel Cross-Build Matrix (`ubuntu-24.04`):** Build both the production
   CLI binary and a dedicated `e2e` executable (`entry: "<pkg>.e2e.main"`) for
   all 6 targets in parallel, sharing cached Zig (SHA-256 verified) and `xwin`
   sysroots. Wrap Unix binaries in `.tar.gz` artifacts so executable bits survive
   artifact upload/download.
3. **Compiler-Free Native E2E Matrix (`ubuntu-24.04`, `ubuntu-24.04-arm`,
   `macos-15`, `windows-2025`, plus `macos-15-intel` / `windows-11-arm` where
   available):** Install **no** Blood, Clang, Zig, MSVC, or `xwin`. Download the
   exact built artifacts, ad-hoc `codesign` on macOS, and execute both the CLI
   smoke suite and the prebuilt `e2e` binary (covering OS-sensitive filesystem,
   tempdir, crypto/RNG, env/UTF-8, and path behavior).
4. **Release:** Publish the exact archives whose binaries passed E2E.

## 7. Toolchain Version Pinning

Always pin exact versions and verify checksums in CI:
- Blood version + installer commit SHA
- Zig version + SHA-256 archive digest (use a fast mirror with `ziglang.org` fallback + `actions/cache`)
- LLVM / `clang` / `llvm-link` / `lld-link` major version
- `xwin` version + `--manifest-version` + `--sdk-version` + `--arch` in the cache key
