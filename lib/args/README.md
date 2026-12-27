# neotales.args

Splits, parses, joins, and builds command-line argument vectors, with shell-safe quoting for POSIX, PowerShell, and cmd.exe.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/args --name neotales.args
```

## What you can do

**Parse declared options.** ⚙️ Boolean options do not consume the next token, `--` keeps the rest in `extra()`, and `try_parse_with` enforces `unknown(false)` while `parse_with` drops unknowns.

```blood
let opts = neotales.args.ParseOptions.new().boolean(["verbose"]).string(["id"])
let parsed = neotales.args.parse_with(["--verbose", "--id", "001", "input.txt", "--", "--later"], opts)
assert parsed.get_bool("verbose") == .Some(true)
assert parsed.get_str("id") == .Some("001")
assert parsed.positional() == ["input.txt"]
assert parsed.extra() == ["--later"]
```

**Quote for a real shell when a string is required.** 🐚 Prefer argv. When you must render one line, use the `try_*` forms for untrusted input.

```blood
assert neotales.args.posix_quote("a b") == "'a b'"
assert neotales.args.powershell_quote("a'b") == "'a''b'"
assert neotales.args.cmd_quote("") == "\"\""
assert neotales.args.try_cmd_quote("a&b")? == "\"a&b\""
```

**Round-trip objects to argv with `splat`.** 📦 Dash-leading values join with `=` so they survive re-parsing.

```blood
let tokens = neotales.args.splat(
    neotales.args.SplatObject.new().option_str("user", "--admin").option_i64("count", -7i64))
assert tokens == ["--user=--admin", "--count=-7"]
```

**Split a command line and edit vectors.** ✂️

```blood
assert neotales.args.split("git commit -m \"Initial commit\"") == ["git", "commit", "-m", "Initial commit"]
let argv = neotales.args.Args.from_items(["git", "status"])
assert argv.prepended("--no-pager").to_unix_string() == "--no-pager git status"
```

Full tables in [recipes](docs/recipes.md) and [reference](docs/reference.md).

## Licence

[MIT](../../LICENSE.md)
