# neotales.win.pe recipes

Nothing to wire for in-memory parsing: call `PeFile.parse(bytes)`. For files, provide `std.sys.Fs` and call `PeFile.parse_file(path)`, which reads at most `MAX_PE_BYTES` and fails with `PeError.Io` (the path is never echoed into the error) when the file cannot be read.

## Parse bytes and read the headers

`PeFile.parse` fills `machine`, `machine_raw`, `number_of_sections`, `time_date_stamp`, `characteristics`, `coff_header`, `format`, `entry_point_rva`, `image_base`, `section_alignment`, `file_alignment`, `size_of_image`, `size_of_headers`, `checksum`, `subsystem`, `subsystem_raw`, `dll_characteristics`, `number_of_rva_and_sizes`, `data_directories`, `optional_header`, and `sections`. Helpers: `is_dll`, `is_executable`, `is_large_address_aware`, `is_aslr`, `is_dep`, `has_cfg`, `has_high_entropy_va`, `has_no_seh`, `file_size`, `rva_to_offset(rva)`, and `data_directory(kind)` with `DataDirectory.is_present`, `rva`, and `file_offset`.

```blood
pub fn headers(bytes: [u8]) -> () fails { neotales.win.pe.PeError } {
    let pe = neotales.win.pe.PeFile.parse(bytes)?
    let machine = pe.machine.raw()
    let plus = pe.format.is_plus()
    let entry = pe.entry_point_rva
}
```

## Check machine, format, and subsystem enums

`MachineType.from_raw(word)` and `raw()` round-trip values such as `.I386` (`0x014C`), `.Amd64` (`0x8664`), `.Arm`, `.Arm64`, `.ArmNt`, and `.Unknown(raw)`. `PeFormat` is `.Pe32` (`0x010B`) or `.Pe32Plus` (`0x020B`). `Subsystem.from_raw` covers `.Native`, `.WindowsGui`, `.Console`, `.EfiApplication`, and `.Unknown(raw)`.

```blood
pub fn kinds(bytes: [u8]) -> () fails { neotales.win.pe.PeError } {
    let pe = neotales.win.pe.PeFile.parse(bytes)?
    let dir = pe.data_directory(.Import)
    match dir {
        .Some(d) => { let present = d.is_present() },
        .None => {},
    }
}
```

## Walk sections

`PeSection` carries `name`, `virtual_size`, `virtual_address`, `raw_size`, `raw_offset`, and `characteristics`, with `is_executable`, `is_readable`, `is_writable`, `has_characteristic(flag)`, and `virtual_span()`. `section_by_name` returns `None` for a missing or empty name.

```blood
pub fn sections(bytes: [u8]) -> () fails { neotales.win.pe.PeError } {
    let pe = neotales.win.pe.PeFile.parse(bytes)?
    for section in pe.sections {
        let span = section.virtual_span()
        let executable = section.is_executable()
    }
    let rdata = pe.section_by_name(".rdata")
}
```

## Walk imports

`imports()` returns `ImportDescriptor` rows with `name` (the DLL, such as `KERNEL32.dll`), `dll_name()`, `functions`, and `function_names()`. Each `ImportFunction` has `name`, `ordinal` (`Option<u32>`), `hint`, `is_by_ordinal()`, and `ordinal_value()`.

```blood
pub fn imports(bytes: [u8]) -> () fails { neotales.win.pe.PeError } {
    let pe = neotales.win.pe.PeFile.parse(bytes)?
    for desc in pe.imports()? {
        for func in desc.functions {
            let by_ordinal = func.is_by_ordinal()
        }
    }
}
```

## Walk exports

`exports()` returns an `Option<ExportDirectory>` with `name` (the DLL name), `dll_name()`, `ordinal_base`, `number_of_functions`, and `symbols`. Each `ExportSymbol` has `name`, `ordinal`, `rva`, `forwarder` (`Option<str>`), `address()`, `is_forwarder()`, and `forwarder_string()`.

```blood
pub fn exports(bytes: [u8]) -> () fails { neotales.win.pe.PeError } {
    let pe = neotales.win.pe.PeFile.parse(bytes)?
    match pe.exports()? {
        .Some(dir) => {
            for sym in dir.symbols {
                let fwd = sym.is_forwarder()
            }
        },
        .None => {},
    }
}
```

## Inspect Authenticode entries and the overlay

`has_authenticode_signature()` reports whether entries exist, and `certificate_entries()` lists them with `offset`, `length`, `revision`, `certificate_type`, `payload_offset`, and `payload_length`, plus `is_pkcs_signed_data()` (revision 2.0) and `is_x509()` (type 2) helpers. This package inspects entries; it does not verify signatures. `has_overlay`, `overlay_offset`, and `overlay_size` describe trailing data past the last section. The `Security` data directory holds a file offset, not an RVA.

```blood
pub fn signed(bytes: [u8]) -> () fails { neotales.win.pe.PeError } {
    let pe = neotales.win.pe.PeFile.parse(bytes)?
    for entry in pe.certificate_entries()? {
        let pkcs = entry.is_pkcs_signed_data()
    }
    let sec = pe.security_directory()
    let off = pe.overlay_offset()
}
```

## Read version resources

`version_info()` returns an `Option<VersionInfo>` with `fixed` (`VsFixedFileInfo`), `file_version` and `product_version` (`Option<VersionParts>`), `string_values`, `string_tables`, and `translations`. `VersionParts.dotted()` renders `major.minor.build.revision`. `VersionInfo.string_value(info, key)` looks up merged strings, where the first table wins on duplicate keys.

```blood
pub fn version(bytes: [u8]) -> () fails { neotales.win.pe.PeError } {
    let pe = neotales.win.pe.PeFile.parse(bytes)?
    match pe.version_info()? {
        .Some(info) => {
            let text = info.file_version_string()
            let company = info.string_value("CompanyName")
        },
        .None => {},
    }
}
```

## Parse a file from disk

`parse_file` reads at most `MAX_PE_BYTES` (64 MiB) and needs `std.sys.Fs`.

```blood
pub fn from_disk(path: str) -> neotales.win.pe.PeFile needs { std.sys.Fs } fails { neotales.win.pe.PeError } {
    neotales.win.pe.PeFile.parse_file(path)?
}
```
