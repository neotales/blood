# neotales.win.pe reference

The package is a pure-Blood Windows PE32 and PE32+ inspector with no FFI and no dependencies. It parses the DOS, COFF, and optional headers, the section table, import and export directories, Authenticode `WIN_CERTIFICATE` entries, `VS_VERSIONINFO` resources, and overlay data, with strict bounds checks throughout, so truncated or malicious inputs fail with `PeError` and never trap.

## Interface

- `PeFile.parse(bytes)` and `PeFile.parse_file(path)` (needs `std.sys.Fs`), with fields for machine, format, entry point, image base, alignments, sizes, checksum, subsystem, dll characteristics, data directories, the full `coff_header` and `optional_header`, and `sections`. Accessors: `is_dll`, `is_executable`, `is_large_address_aware`, `is_aslr`, `is_dep`, `has_cfg`, `has_high_entropy_va`, `has_no_seh`, `file_size`, `rva_to_offset(rva)`, `section_by_name(name)`, `data_directory(kind)`, `security_directory()`, `imports()`, `exports()`, `certificate_entries()`, `has_authenticode_signature()`, `has_overlay()`, `overlay_offset()`, `overlay_size()`, and `version_info()`.
- Header structs: `CoffHeader` (with `is_dll`, `is_executable`, `is_large_address_aware`), `OptionalHeader` (with `has_cfg`, `has_high_entropy_va`, `has_no_seh`, `is_aslr`, `is_dep`), `PeSection`, `DataDirectory` (with `is_present`, `rva`, `file_offset`), `ImportDescriptor`, `ImportFunction`, `ExportDirectory`, `ExportSymbol`, and `CertificateEntry`.
- Enums: `MachineType`, `PeFormat` (`.Pe32`, `.Pe32Plus`, with `magic()` and `is_plus()`), `Subsystem`, and `DataDirectoryKind` (`.Export`, `.Import`, `.Resource`, `.Exception`, `.Security`, `.BaseRelocation`, `.Debug`, `.Architecture`, `.GlobalPtr`, `.Tls`, `.LoadConfig`, `.BoundImport`, `.Iat`, `.DelayImport`, `.ClrRuntime`, `.Reserved`, with `index()` and `from_index()`). Version types: `VersionInfo`, `VsFixedFileInfo`, `VersionParts`, `StringTable`, and `Translation`.

## Platform access

Everything is pure Blood over the input bytes: header, section, import, export, certificate, resource, and version parsing, plus RVA translation. The only OS call is `parse_file` reading the file through `std.sys.Fs`, capped at `MAX_PE_BYTES`. Caps also bound sections (`MAX_SECTIONS`), import descriptors and functions, export functions and strings, certificate entries, and version resource sizes and counts.

## Supported vs not yet supported

| Capability | Status |
| --- | --- |
| PE32 and PE32+ headers, sections, imports, exports | Supported (pure Blood) |
| Authenticode certificate entry listing | Supported (inspection only) |
| Signature verification | Not supported; entries are listed, not verified |
| `VS_VERSIONINFO` fixed info, string tables, and translations | Supported |
| Overlay detection | Supported |
| Loading or executing PE images | Not supported |

## Types and errors

- `PeError` variants: `TooLarge(str)`, `InvalidHeader(str)`, `InvalidImportTable(str)`, `InvalidExportTable(str)`, `InvalidResource(str)`, `InvalidCertificate(str)`, and `Io`. Payloads name the bound or the malformed structure. `describe` returns a short message.
- `DataDirectory` fields: `kind`, `virtual_address`, `size`. For `.Security` the address field is a file offset of the certificate table, not an RVA. `rva()` returns `None` for absent entries (and for `.Security`); `file_offset()` maps through the section table.

Truncated DOS, signature, COFF, optional-header, or section data fails with `InvalidHeader`. A malformed import or export directory fails with `InvalidImportTable` or `InvalidExportTable` only when the directory is present; an absent directory returns empty or absent results. Counts over the caps fail with `TooLarge`.
