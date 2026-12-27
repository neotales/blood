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

## 5. Prebuilt E2E Binaries & Compiler-Free Target Runners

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

## 6. Toolchain Version Pinning

Always pin exact versions and verify checksums in CI:
- Blood version + installer commit SHA
- Zig version + SHA-256 archive digest (use a fast mirror with `ziglang.org` fallback + `actions/cache`)
- LLVM / `clang` / `llvm-link` / `lld-link` major version
- `xwin` version + `--manifest-version` + `--sdk-version` + `--arch` in the cache key
