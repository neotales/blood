# neotales.run_script

Builds `neotales.exec` commands for 28 script runtimes, passing script arguments as argv instead of interpolating them into source.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/run_script --name neotales.run_script
```

## What you can do

**Build a runtime command.** ▶️ The builder validates runtime-specific combinations and keeps arguments out of the source text.

```blood
let command = neotales.run_script.Deno.inline("console.log(Deno.args)")
    .args(["one", "two"])
    .build()?
assert command.get_args().len() > 0u64
let py = neotales.run_script.Python.inline("print(1)").arg("a").build()?
assert py.get_args() == ["-c", "print(1)", "a"]
```

**Run inline source through a private temporary file when the runtime needs a file.** 📄 `run_temp_output` builds, runs, and always deletes any temp file it created, including on failure.

```blood
let output = neotales.run_script.Deno.inline("console.log(Deno.args)")
    .args(["a"])
    .run_temp_output()?
```

**Opt in to wider permissions explicitly.** 🔓 Deno gets no `-A` and PowerShell gets no `-ExecutionPolicy Bypass` unless you call `allow_all()` or `bypass()`. See [recipes](docs/recipes.md) and [reference](docs/reference.md) for all 28 runtimes.

## Licence

[MIT](../../LICENSE.md)
