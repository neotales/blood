#!/usr/bin/env bash
# Cross-build tools/xplat_tests (Blood v0.0.30) from Linux, following
# docs/cross-compilation.md strictly:
#   * BLOOD_CPU=generic (no host-aggressive target-cpu in IR)
#   * fail closed on `native-src:` in MANIFEST.txt (C FFI would be
#     silently dropped by a *.ll-only link)
#   * cflags: preserved from MANIFEST.txt
#   * linux-arm64: xargs-parallel clang shards, zig cc link (glibc 2.28, PIE)
#   * macos-*: llvm-link with 0000-*.ll FIRST (0021-rt.ll has no datalayout
#     on Unix), single-bitcode clang --target={arm64,x86_64}-apple-macosx14.0,
#     zig cc link (Zig >= 0.17.1 required for x86_64 Mach-O)
#   * windows-amd64: clang shards + lld-link against an xwin splat
#     ($XWIN_DIR), PE machine header verified as 0x8664
#
# Usage: eng/cross-build-xplat-tests.sh <slug> [out-dir]
#   slug:    linux-arm64 | macos-arm64 | macos-amd64 | windows-amd64
#   out-dir: default dist/xplat-tests/<slug>
# Env: XWIN_DIR (windows-amd64 only), KEEP_IR=1 keeps the IR scratch dir.
set -euo pipefail

SLUG="${1:?usage: cross-build-xplat-tests.sh <linux-arm64|macos-arm64|macos-amd64|windows-amd64> [out-dir]}"
OUT_DIR="${2:-dist/xplat-tests/$SLUG}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"
case "$OUT_DIR" in
  /*) ;;
  *) OUT_DIR="$ROOT/$OUT_DIR" ;;
esac

case "$SLUG" in
  linux-arm64)   TRIPLE="aarch64-unknown-linux-gnu" ;;
  macos-arm64)   TRIPLE="aarch64-apple-darwin" ;;
  macos-amd64)   TRIPLE="x86_64-apple-darwin" ;;
  windows-amd64) TRIPLE="x86_64-pc-windows-msvc" ;;
  *) echo "ERROR: unknown slug '$SLUG'" >&2; exit 1 ;;
esac

command -v blood >/dev/null || { echo "ERROR: blood not on PATH" >&2; exit 1; }
command -v clang >/dev/null || { echo "ERROR: clang not on PATH" >&2; exit 1; }
clang --version | head -n 1
if command -v llvm-link >/dev/null; then llvm-link --version | head -n 1; fi

IR_DIR="$(mktemp -d)"
cleanup() { [ "${KEEP_IR:-0}" = "1" ] || rm -rf "$IR_DIR"; }
trap cleanup EXIT
mkdir -p "$OUT_DIR" "$IR_DIR/obj"

echo "== emit IR ($SLUG, $TRIPLE)"
export BLOOD_CPU=generic
blood build tools/xplat_tests --emit ir --target "$TRIPLE" -o "$IR_DIR"

# Fail closed on C FFI: a *.ll-only link would silently skip native-src.
if grep -q '^native-src:' "$IR_DIR/MANIFEST.txt"; then
  echo "ERROR: MANIFEST.txt contains native-src: C FFI entries; refusing to link (fail closed):" >&2
  grep '^native-src:' "$IR_DIR/MANIFEST.txt" >&2
  exit 1
fi

read -r -a CFLAGS <<< "$(sed -n 's/^cflags: //p' "$IR_DIR/MANIFEST.txt" | head -n 1)"
echo "cflags: ${CFLAGS[*]}"

compile_shards_parallel() {
  local jobs="${JOBS:-$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 4)}"
  local pids=() pid f obj failed=0
  for f in "$IR_DIR"/*.ll; do
    obj="$IR_DIR/obj/$(basename "$f" .ll).o"
    clang -c "${CFLAGS[@]}" "$f" -o "$obj" &
    pids+=($!)
    if [ "${#pids[@]}" -ge "$jobs" ]; then
      for pid in "${pids[@]}"; do wait "$pid" || failed=1; done
      pids=()
    fi
  done
  for pid in "${pids[@]}"; do wait "$pid" || failed=1; done
  [ "$failed" = "0" ] || { echo "ERROR: shard compilation failed" >&2; exit 1; }
}

package_unix() {
  local bin_text="$1"
  local stage="$IR_DIR/stage"
  mkdir -p "$stage"
  cp "$bin_text" "$stage/xplat-tests"
  chmod +x "$stage/xplat-tests"
  tar -czf "$OUT_DIR/xplat-tests-$SLUG.tar.gz" -C "$stage" xplat-tests
  echo "artifact: $OUT_DIR/xplat-tests-$SLUG.tar.gz"
}

case "$SLUG" in
  linux-arm64)
    command -v zig >/dev/null || { echo "ERROR: zig not on PATH" >&2; exit 1; }
    zig version
    compile_shards_parallel
    zig cc -target aarch64-linux-gnu.2.28 -fPIC -pie -s \
      -o "$IR_DIR/xplat-tests" "$IR_DIR"/obj/*.o -lm
    file "$IR_DIR/xplat-tests" || true
    package_unix "$IR_DIR/xplat-tests"
    ;;
  macos-arm64|macos-amd64)
    command -v zig >/dev/null || { echo "ERROR: zig not on PATH" >&2; exit 1; }
    command -v llvm-link >/dev/null || { echo "ERROR: llvm-link not on PATH" >&2; exit 1; }
    ZIG_VERSION="$(zig version)"
    echo "zig: $ZIG_VERSION (macOS x86_64 requires >= 0.17.1)"
    if [ "$(printf '%s\n%s\n' "0.17.1" "$ZIG_VERSION" | sort -V | head -n 1)" != "0.17.1" ]; then
      echo "ERROR: Zig >= 0.17.1 required for macOS targets, found $ZIG_VERSION" >&2
      exit 1
    fi
    if [ "$SLUG" = "macos-arm64" ]; then
      MAC_ARCH="arm64"; ZIG_TARGET="aarch64-macos.14.0"
    else
      MAC_ARCH="x86_64"; ZIG_TARGET="x86_64-macos.14.0"
    fi
    # Verify all non-empty datalayouts agree (0021-rt.ll omits it on Unix).
    layouts="$(grep -h '^target datalayout' "$IR_DIR"/*.ll | sort -u | wc -l | tr -d ' ')"
    if [ "$layouts" -gt 1 ]; then
      echo "ERROR: shard datalayouts disagree ($layouts distinct)" >&2
      grep -h '^target datalayout' "$IR_DIR"/*.ll | sort -u >&2
      exit 1
    fi
    first="$(ls "$IR_DIR"/0000-*.ll | head -n 1)"
    rest="$(ls "$IR_DIR"/*.ll | grep -v "^$first$" || true)"
    # shellcheck disable=SC2086 # $rest is a word list of shard paths
    llvm-link -o "$IR_DIR/merged.bc" "$first" $rest
    filtered=()
    for c in "${CFLAGS[@]}"; do
      case "$c" in --target=*) ;; *) filtered+=("$c") ;; esac
    done
    clang -c "${filtered[@]}" "--target=$MAC_ARCH-apple-macosx14.0" \
      "$IR_DIR/merged.bc" -o "$IR_DIR/merged.o"
    zig cc -target "$ZIG_TARGET" -o "$IR_DIR/xplat-tests" "$IR_DIR/merged.o" -lm
    file "$IR_DIR/xplat-tests" || true
    package_unix "$IR_DIR/xplat-tests"
    ;;
  windows-amd64)
    [ -n "${XWIN_DIR:-}" ] || { echo "ERROR: XWIN_DIR must point at an xwin splat dir" >&2; exit 1; }
    command -v lld-link >/dev/null || { echo "ERROR: lld-link not on PATH" >&2; exit 1; }
    lld-link --version | head -n 1
    compile_shards_parallel
    # Rename .o -> .obj list for lld-link response file.
    for o in "$IR_DIR"/obj/*.o; do printf '"%s"\n' "$o"; done > "$IR_DIR/objects.rsp"
    lld-link /OUT:"$IR_DIR/xplat-tests.exe" /Brepro /NODEFAULTLIB:libcmt \
      /STACK:8388608 /OPT:REF /OPT:SAFEICF /DEBUG:NONE \
      "/LIBPATH:$XWIN_DIR/crt/lib/x86_64" \
      "/LIBPATH:$XWIN_DIR/sdk/lib/um/x86_64" \
      "/LIBPATH:$XWIN_DIR/sdk/lib/ucrt/x86_64" \
      "@$IR_DIR/objects.rsp" \
      kernel32.lib synchronization.lib bcrypt.lib ws2_32.lib \
      legacy_stdio_definitions.lib msvcrt.lib ucrt.lib vcruntime.lib
    # Verify PE machine header is AMD64 (0x8664).
    python3 - "$IR_DIR/xplat-tests.exe" <<'PY'
import struct, sys
data = open(sys.argv[1], "rb").read(4096)
assert data[:2] == b"MZ", "missing MZ header"
pe_off = struct.unpack_from("<I", data, 0x3C)[0]
machine = struct.unpack_from("<H", data, pe_off + 4)[0]
assert machine == 0x8664, f"PE machine 0x{machine:04x} != 0x8664"
print(f"PE machine OK: 0x{machine:04x}")
PY
    cp "$IR_DIR/xplat-tests.exe" "$OUT_DIR/xplat-tests.exe"
    stage="$IR_DIR/stage"; mkdir -p "$stage"
    cp "$IR_DIR/xplat-tests.exe" "$stage/xplat-tests.exe"
    if command -v zip >/dev/null; then
      (cd "$stage" && zip -q "$OUT_DIR/xplat-tests-windows-amd64.zip" xplat-tests.exe)
    else
      python3 - "$stage/xplat-tests.exe" "$OUT_DIR/xplat-tests-windows-amd64.zip" <<'PY'
import sys, zipfile
with zipfile.ZipFile(sys.argv[2], "w", zipfile.ZIP_DEFLATED) as z:
    z.write(sys.argv[1], "xplat-tests.exe")
PY
    fi
    echo "artifact: $OUT_DIR/xplat-tests.exe (+ .zip)"
    ;;
esac
echo "cross-build OK: $SLUG -> $OUT_DIR"
