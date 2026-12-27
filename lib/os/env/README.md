# neotales.os.env

Builds checked in-memory environments, expands templates, edits PATH values, and renders shell diffs without touching the real process environment.

[![Neotales](https://github.com/neotales/brand/raw/main/assets/logo.png)](https://github.com/neotales/blood)

[![CI](https://github.com/neotales/blood/actions/workflows/ci.yml/badge.svg?branch=dev)](https://github.com/neotales/blood/actions/workflows/ci.yml)

## Install

```sh
blood pkg add github:neotales/blood@v0.0.3 --path lib/os/env --name neotales.os.env
```

## What you can do

**Keep edits in memory only.** 🌿 `Environment` is an insertion-ordered, platform-aware map. `MutableEnv` and `ProcessEnv` edits never call an OS environment API, so child processes and C libraries do not see them. See [safe and unsafe mutation](docs/recipes.md#safe-mutation-versus-unsafe-mutation).

```blood
provide { std.sys.Env.Test, neotales.os.env.MutableEnv.Live } {
    neotales.os.env.MutableEnv.set("ROOT", "/opt/demo")?
    let value = neotales.os.env.expand(r#"${ROOT}/bin"#, neotales.os.env.MutableEnv.snapshot())?
    assert value == "/opt/demo/bin"
    assert neotales.os.env.MutableEnv.unset("ROOT")?
}
```

**Expand templates with defaults and required checks.** 📝 Missing names expand to empty text unless an operator says otherwise.

```blood
let env = neotales.os.env.Environment.new(.Unix)
env.insert("ROOT", "/opt/demo")?
assert neotales.os.env.expand(r#"$ROOT/bin:${MISSING:-/fallback}"#, env)? == "/opt/demo/bin:/fallback"
assert neotales.os.env.expand(r#"${ROOT:?ROOT is required}"#, env)? == "/opt/demo"
```

**Edit PATH without hand-joining separators.** 🛤️ Prepend, append, and remove validate entries and use `:` on Unix or `;` on Windows.

```blood
let env = neotales.os.env.Environment.new(.Unix)
env.insert("PATH", "/usr/bin")?
assert env.prepend_path("/opt/demo/bin")?
assert env.path() == .Some("/opt/demo/bin:/usr/bin")
assert env.has_path("/opt/demo/bin")
```

**Record and render a diff for a shell profile.** 🐚 `EnvDiff` validates keys, applies atomically, and renders `sh`, `bash`, `zsh`, `fish`, PowerShell, or Nushell text.

```blood
let diff = neotales.os.env.EnvDiff.new()
diff.set("APP_MODE", "prod")?
diff.path_prepend("PATH", "/opt/demo/bin")?
let script = diff.render(.Bash)?
assert script.contains("APP_MODE")
```

For the pure versus FFI split, read [recipes](docs/recipes.md) and [reference](docs/reference.md). For real process mutation, use the separate opt-in package [`neotales.os.env.unsafe`](../env_unsafe/README.md).

## Licence

[MIT](../../../LICENSE.md)
