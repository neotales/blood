# neotales.args

Splits, parses, joins, and builds command-line argument vectors.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/args --name neotales.args
```

## What you can do ⚙️

**Parse declared options.** Boolean options do not consume the next token. `--` keeps the remaining tokens in `extra()`.

```blood
let opts = neotales.args.ParseOptions.new().boolean(["verbose"]).string(["id"])
let parsed = neotales.args.parse_with(["--verbose", "--id", "001", "input.txt", "--", "--later"], opts)
assert parsed.get_bool("verbose") == .Some(true)
assert parsed.get_str("id") == .Some("001")
assert parsed.positional() == ["input.txt"]
assert parsed.extra() == ["--later"]
```

**Build argv tokens.** Display joins quote for humans and are not shell command lines.

```blood
let tokens = neotales.args.splat(
    neotales.args.SplatObject.new().option_str("user", "--admin").option_i64("count", -7i64))
assert tokens == ["--user=--admin", "--count=-7"]
```

**Edit an argument vector.** The by-value builder returns a new vector with the prefix added.

```blood
let argv = neotales.args.Args.from_items(["git", "status"])
assert argv.prepended("--no-pager").to_unix_string() == "--no-pager git status"
```

## Licence

[MIT](../../LICENSE.md)
