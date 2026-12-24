# neotales.win.pe

A pure-Blood Windows PE32/PE32+ binary inspector: parse DOS and COFF
headers, the optional header, the section table, import and export
directories, Authenticode `WIN_CERTIFICATE` entries, `VS_VERSIONINFO`
resources, and overlay data — with **zero FFI and zero dependencies**, so
the package builds and runs identically on Linux, macOS, and Windows.

| Platform | Behavior |
| --- | --- |
| Windows | Full parsing of PE32/PE32+ images (no Win32 APIs involved); `parse_file` needs `std.sys.Fs` wired |
| Linux / macOS | Identical parsing; `parse_file` needs `std.sys.Fs` wired |

Malformed or truncated inputs never trap: every offset, count, and
length is bounds-checked before use and failures come back as
`PeError` values carrying short generic reasons (never bytes or paths
from the input), so errors are always safe to log.

## Install

This package lives at `lib/win/pe` in the `neotales/blood` workspace
(`package.blood` declares `neotales.win.pe` 0.1.0 with `deps: []`).
Consume it from another Blood project with:

```sh
blood pkg add github:neotales/blood@v0.1.0 --path lib/win/pe
```

All symbols live in the `neotales.win.pe` namespace. Examples below are
written as a consumer in another namespace would write them.

## How it works

`PeFile.parse(bytes)` validates the DOS header (`MZ`, `e_lfanew` pointing
past the 64-byte DOS stub), the `PE\0\0` signature, the 20-byte COFF
header, the optional header (magic `0x10B` for PE32, `0x20B` for
PE32+), the section table, and every section's raw-data range.
Directory payloads are then parsed lazily — and strictly — by the
plain accessors (`imports()`, `exports()`, `version_info()`,
`certificate_entries()`): each fails with `PeError` on a malformed
directory and returns an empty/absent result only when the
corresponding directory is absent. `DataDirectory.rva()` /
`file_offset()` return `Option<u32>` (`.Some` only for non-`Security`
/ `Security` entries respectively), since the security entry's
address is a file offset, not an RVA.

Safety limits (all enforced before allocation-like scans):

- Image size: `MAX_PE_BYTES` (64 MiB), sections: `MAX_SECTIONS` (256).
- Imports: `MAX_IMPORT_DESCRIPTORS` (4096) descriptors,
  `MAX_IMPORT_FUNCTIONS` (65536) thunks per descriptor,
  `MAX_TOTAL_IMPORT_FUNCTIONS` (65536) thunks across *all* descriptors,
  `MAX_IMPORT_STRING_BYTES` (4 MiB) of decoded DLL/function names in
  total, and an 8 KiB cap on any single followed name string.
- Exports: `MAX_EXPORT_FUNCTIONS` (1,000,000) functions/names and
  `MAX_EXPORT_STRING_BYTES` (8 MiB) of decoded DLL/export/forwarder
  strings in total. Repeated RVAs are charged on every decode, so one
  shared long string cannot be amplified into gigabytes of copies.
- Version resources: `MAX_VERSION_RESOURCE_BYTES` (1 MiB) payload,
  `MAX_RSRC_ENTRIES` (4096) resource-directory entries per level,
  `MAX_VERSION_STRINGS` (1024) version strings, and at most
  `MAX_VERSION_TRANSLATIONS` (128) retained translations.
- Certificates: `MAX_CERTIFICATE_ENTRIES` (1024) `WIN_CERTIFICATE`
  entries per table.
- `parse_file` reads through a bounded regular-file read
  (`MAX_PE_BYTES`): non-regular files, directories, and oversize files
  are refused before allocation, and a writerless FIFO cannot hang it.

Section headers are validated for raw-data/header overlap, overlapping
raw or virtual ranges between sections, and virtual ranges running past
the 32-bit RVA space. Import/export tables and strings are confined to
the headers region or the one section backing them, so a string cannot
spill from `.rdata` into `.rsrc`, the overlay, or the certificate table.
A directory entry with a non-zero size but a zero address is malformed:
`imports()`, `exports()`, `version_info()`, and `certificate_entries()`
fail on it (for the security entry, `security_directory()` simply
returns `None` and the overlay is not clipped).

Note on the security directory: unlike every other directory entry, its
`virtual_address` is a **file offset**, not an RVA. `rva_to_offset()`
therefore does not translate it; use `security_directory()` together
with `certificate_entries()` instead.

## Examples

### 1. Parse a file and read its headers

```blood
pub fn inspect_app() -> neotales.win.pe.PeFile needs { std.sys.Fs } fails { neotales.win.pe.PeError } {
    neotales.win.pe.PeFile.parse_file("C:\\apps\\myapp.exe")?
}
```

`parse_file(path)` fails with `PeError.Io` when the file cannot be
read, and with `PeError.TooLarge` for a regular file over
`MAX_PE_BYTES`. From bytes instead: `PeFile.parse(bytes)` where `bytes` is a
`Vec<u8>` (or any `[u8]` view). The resulting `PeFile` exposes flat
mirrors of the COFF and optional-header fields:

```blood
let pe = inspect_app()?
assert pe.machine == .Amd64                  // MachineType: I386, Amd64, Arm, Arm64, ArmNt, Unknown(u16)
assert pe.format == .Pe32Plus                 // PeFormat: Pe32 | Pe32Plus
assert pe.subsystem == .WindowsGui            // Subsystem: Console, WindowsGui, Native, EfiApplication, Unknown(u16)
assert pe.image_base == 0x140000000u64
assert pe.entry_point_rva != 0u32
assert pe.is_executable()
assert !pe.is_dll()
assert pe.is_large_address_aware()
assert pe.is_aslr() && pe.is_dep()            // DLL-characteristic helpers
assert pe.has_high_entropy_va() && pe.has_cfg() && pe.has_no_seh()
```

The full `coff_header` and `optional_header` structs are also on the
value (`pe.coff_header.machine`, `pe.optional_header.data_directories`),
and raw header words stay available as `machine_raw` / `subsystem_raw`.
Map raw values yourself with `MachineType.from_raw(word)` /
`Subsystem.from_raw(word)` (and back with `.raw()`).

### 2. Sections and RVA translation

```blood
pub fn text_section(pe: neotales.win.pe.PeFile) -> Option<neotales.win.pe.PeSection> {
    pe.section_by_name(".text")
}

let offset = pe.rva_to_offset(0x1010u32)   // Option<u32>: None when not backed by file data
```

`PeSection` carries `name`, `virtual_size`, `virtual_address`,
`raw_size`, `raw_offset`, and `characteristics`, plus `is_executable()` /
`is_readable()` / `is_writable()` helpers. `rva_to_offset` maps header
RVAs 1:1, resolves section RVAs through raw data, and returns `None`
for unmapped RVAs and for the virtual-only tail of a section (past its
raw data).

### 3. Imports

```blood
pub fn main_dlls(pe: neotales.win.pe.PeFile) -> Vec<str> fails { neotales.win.pe.PeError } {
    let out: Vec<str> = []
    for desc in pe.imports()? {
        out.push(desc.name.clone())        // ImportDescriptor.name (also .dll_name())
    }
    out
}
```

Each `ImportDescriptor` holds `functions: Vec<ImportFunction>` in thunk
order. A named import has `name` set and `hint` from the hint/name
table; an ordinal import has `name == ""`, `ordinal == .Some(n)`, and
`is_by_ordinal()` true. `desc.function_names()` returns just the names
(`""` for ordinal imports). `pe.imports()` returns `[]` when the
image has no import directory and fails with `PeError` when one is
present but malformed.

### 4. Exports

```blood
let dir = pe.exports()?   // Option<ExportDirectory>; None when the image exports nothing
```

`ExportDirectory` has `name` (the DLL name), `ordinal_base`, and
`symbols: Vec<ExportSymbol>` in ordinal order. Each symbol has `name`
(`""` for ordinal-only exports), `ordinal`, `rva`, and `forwarder`
(`Option<str>`, e.g. `.Some("NTDLL.RtlFoo")`); `is_forwarder()` and
`forwarder_string()` cover the common checks. A malformed export
directory fails with `PeError` rather than reading as `None`.

### 5. Authenticode inspection

```blood
if pe.has_authenticode_signature()? {
    for cert in pe.certificate_entries()? {
        // cert.offset / .length / .revision / .certificate_type
        // cert.payload_offset / .payload_length
        let pkcs = cert.is_pkcs_signed_data()   // wCertificateType == 2
    }
}
```

`security_directory()` returns the raw `DataDirectory` entry (its
`virtual_address` is the certificate table's file offset — see the note
above). `certificate_entries()` parses the `WIN_CERTIFICATE` headers and
fails with `PeError` on a malformed table (so
`has_authenticode_signature()?` distinguishes an unsigned image
from a corrupt signature table). This inspects the embedded table only; it
does not verify the signature cryptographically.

### 6. Version information

```blood
let info = pe.version_info()?   // Option<VersionInfo>
```

`VersionInfo` carries the fixed binary version (`file_version` /
`product_version` as `VersionParts { major, minor, build, revision }`,
plus `.dotted()` / `file_version_string()` rendering `"1.2.3.4"`), the
full `VsFixedFileInfo`, merged `string_values` (also
`string_value(key)`), per-language `string_tables`, and VarFileInfo
`translations`, parsed from the `RT_VERSION` resource under `.rsrc`.
`version_info()` returns `None` only when there is no version
resource at all; a present-but-malformed resource fails with `PeError`.

### 7. Overlay data

```blood
let has_extra = pe.has_overlay()
let at = pe.overlay_offset()   // Option<u32>
let size = pe.overlay_size()   // u32, 0 when there is none
```

The overlay is the trailing data after the last section's raw data,
excluding any Authenticode certificate table. Only a validly placed
certificate table (present, 8-byte aligned, wholly inside the file, and
starting at or after the end of the section data) is excluded; a
malformed or section-overlapping security directory is ignored here
and does not clip `overlay_offset()`/`overlay_size()`. It is where appended
data (installers, self-extracting stubs, steganographic payloads)
lives, which makes it a useful triage signal.

## Errors

Every failure is a `PeError` — `TooLarge`, `InvalidHeader`,
`InvalidImportTable`, `InvalidExportTable`, `InvalidResource`,
`InvalidCertificate` (each carrying a short generic reason), or
`Io` for `parse_file` read failures. `describe()` renders a
one-line summary. Reasons are fixed strings chosen by this package; no
input bytes, paths, or names are ever echoed into an error value.

## Testing

```sh
blood test lib/win/pe
blood check
blood lint lib/win/pe
```

The suite (`src/pe_tests.blood`) builds synthetic PE32 and PE32+ images
in memory — DOS/COFF/optional headers, three sections, import
descriptors with named and ordinal thunks (both thunk widths), an
export directory with a forwarder, a `VS_VERSIONINFO` blob with string
table and translation, `WIN_CERTIFICATE` tables, and overlay tails —
and asserts header decoding, section lookup, RVA translation (including
gaps and virtual tails), imports/exports/Authenticode/version/overlay
extraction for both PE32 and PE32+, `parse_file` through an in-memory
filesystem (including oversize and NUL-path refusal), regression tests
for characteristics-at-+36, export ordinal overflow, out-of-range name
ordinals, import/export amplification caps, zero-address sized
directories, section/header/certificate overlaps, and reserved import
thunk bits, and clean `PeError` rejections for truncated headers, wild
`e_lfanew` values, oversized tables, and malformed directory payloads. It reads no real
PE files, so it is safe in CI on every OS.

## API summary

| Symbol | Kind | Notes |
| --- | --- | --- |
| `PeFile` | struct | Parsed image; `parse(bytes)`, `parse_file(path)` (needs `std.sys.Fs`) |
| `PeFile` accessors | methods | `is_dll`, `is_executable`, `is_large_address_aware`, `is_aslr`, `is_dep`, `has_cfg`, `has_no_seh`, `has_high_entropy_va`, `file_size`, `data_directory(kind)` |
| `PeFile` directories | methods | `imports`, `exports`, `version_info`, `certificate_entries` (all strict, `fails { PeError }`), `security_directory`, `has_authenticode_signature` (`fails { PeError }`) |
| `PeFile` sections | methods | `rva_to_offset(rva)`, `section_by_name(name)`, `overlay_offset()`, `overlay_size()`, `has_overlay()` |
| `CoffHeader` / `OptionalHeader` | structs | Full COFF and optional headers, with the `is_dll` / ASLR / DEP / CFG flag helpers on each |
| `PeSection` | struct | `name`, `virtual_size`, `virtual_address`, `raw_size`, `raw_offset`, `characteristics` (read at the spec offset +36); `is_executable`, `is_readable`, `is_writable`, `has_characteristic`, `virtual_span` |
| `MachineType` / `Subsystem` / `PeFormat` | enums | Normalized header fields with `from_raw` / `raw` (and `is_plus` / `magic` for the format) |
| `DataDirectory` / `DataDirectoryKind` | struct / enum | The 16 standard entries (`Export` … `ClrRuntime`, plus `Reserved` at index 15); `is_present`, `rva`, `file_offset` |
| `ImportDescriptor` / `ImportFunction` | structs | DLL name plus named/ordinal imports (`hint`, `ordinal`, `is_by_ordinal`) |
| `ExportDirectory` / `ExportSymbol` | structs | DLL name, ordinal base, symbols with `forwarder` strings |
| `CertificateEntry` | struct | One `WIN_CERTIFICATE` entry; `is_pkcs_signed_data`, `is_x509`, `revision_major` |
| `VersionInfo` / `VersionParts` / `VsFixedFileInfo` | structs | Fixed versions, `string_values`, `string_tables`, `translations` |
| `StringTable` / `Translation` | structs | One language/codepage table (`entries` is a `std.SecureMap<str, str>`, as is `VersionInfo.string_values` — keys come from untrusted inputs; read with `get_cloned`/`get_view` instead of the old `Map.lookup`) and one `(language, codepage)` pair |
| `PeError` | enum | `TooLarge`, `InvalidHeader`, `InvalidImportTable`, `InvalidExportTable`, `InvalidResource`, `InvalidCertificate`, `Io`; `describe()` |
