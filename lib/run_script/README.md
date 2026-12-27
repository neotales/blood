# neotales.run_script

Builds `neotales.exec` commands for 28 script runtimes without inserting arguments into source code.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/run_script --name neotales.run_script
```

## What you can do ▶️

**Build a runtime command.** The builder validates runtime-specific argument combinations.

```blood
let command = neotales.run_script.Deno.inline("console.log(Deno.args)")
    .args(["one", "two"])
    .build()?
assert command.get_args().len() > 0u64
```

**Run inline source through a private temporary file.** The scoped terminal removes the file after execution, including on failure.

```blood
provide { std.sys.Host } {
    let output = neotales.run_script.Deno.inline("console.log(Deno.args)")
        .args(["a"])
        .run_temp_output()?
}
```

## Licence

[MIT](../../LICENSE.md)
