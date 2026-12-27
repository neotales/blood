# neotales.win.pe

Inspects Windows PE32 and PE32+ binaries in pure Blood: DOS, COFF, and optional headers, sections, imports, exports, Authenticode certificates, version resources, and overlays.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/win/pe --name neotales.win.pe
```

No FFI and no dependencies, so it builds and runs identically on Linux, macOS, and Windows. `PeFile.parse_file` additionally needs `std.sys.Fs`.

## What you can do

**Parse headers and check hardening flags.** Parsing is bounded and malformed input returns `PeError`, never a trap. `is_aslr`, `is_dep`, `has_cfg`, and friends read the optional header directly. 🔎

```blood
pub fn inspect(bytes: [u8]) -> () fails { neotales.win.pe.PeError } {
    let pe = neotales.win.pe.PeFile.parse(bytes)?
    assert pe.is_executable()
    assert pe.format.is_plus()
    assert pe.is_aslr()
}
```

**Read imports, exports, and sections.** Missing directories return an empty or absent result; malformed present directories fail. Section lookup is by the 8-byte trimmed name. 📂

```blood
pub fn tables(bytes: [u8]) -> () fails { neotales.win.pe.PeError } {
    let pe = neotales.win.pe.PeFile.parse(bytes)?
    for desc in pe.imports()? {
        let dll = desc.dll_name()
        let names = desc.function_names()
    }
    let exports = pe.exports()?
    let text = pe.section_by_name(".text")
}
```

**Read version info, certificate entries, and the overlay.** `version_info` decodes `VS_VERSIONINFO`; `certificate_entries` lists `WIN_CERTIFICATE` rows without verifying signatures. 📄

```blood
pub fn meta(bytes: [u8]) -> () fails { neotales.win.pe.PeError } {
    let pe = neotales.win.pe.PeFile.parse(bytes)?
    let signed = pe.has_authenticode_signature()?
    let version = pe.version_info()?
    let overlay = pe.overlay_size()
}
```

For wiring, recipes, and the platform reference, see the [recipes](docs/recipes.md) and the [reference](docs/reference.md).

## Licence

[MIT](../../../LICENSE.md)
