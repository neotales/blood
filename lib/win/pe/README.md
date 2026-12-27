# neotales.win.pe

Inspects PE32 and PE32+ headers, sections, imports, exports, resources, and overlays.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/win/pe --name neotales.win.pe
```

## What you can do

**Inspect bytes without platform APIs.** Parsing is bounded and malformed input returns `PeError`. 🔎

```blood
let pe = neotales.win.pe.PeFile.parse(bytes)?
assert pe.is_executable()
assert pe.format == .Pe32Plus
let text = pe.section_by_name(".text")
```

**Read imports and exports.** Missing directories return an empty or absent result; malformed present directories fail.

```blood
for descriptor in pe.imports()? {
    let dll_name = descriptor.name
}
let exports = pe.exports()?
```

`parse_file` requires `std.sys.Fs` and reads at most `MAX_PE_BYTES`. This package inspects embedded Authenticode certificate entries but does not verify signatures.

## Licence

[MIT](../../../LICENSE.md)
