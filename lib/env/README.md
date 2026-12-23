# env

Expand environment templates and build PATH and shell edits without changing
the parent process. A faithful Blood port of
[`neotales-env`](https://github.com/neotales/rs-env) (zero external
dependencies; Blood `std` only), with two documented additions described
below.

## Install

This package lives at `lib/env` in the `neotales/blood` workspace:

```blood
Package { name: "env" }
```

Consume it from another Blood project with
`blood pkg add github:neotales/blood@v0.1.0 --path lib/env`.

## What you can do

**Expand from an explicit lookup.** `expand_with` borrows values from your
lookup. A missing name expands to an empty string unless the template
supplies a default.

```blood
let bin = expand_with("$ROOT/bin", { name => if name == "ROOT" { .Some("/opt/demo") } else { .None } })?
// bin == "/opt/demo/bin"
```

**Keep assignments in a scope.** Use `ExpandOptions.expand_in` when
assignments should survive across calls. Plain `expand` reads its `scope`
argument but discards assignments. Neither reads the process by default,
and `$(...)` stays literal (no command execution).

```blood
let scope = Environment.new(.Unix)
let opts = ExpandOptions.new()
let bin = opts.expand_in("${ROOT:=/opt/demo}/bin", mut scope)?
// bin == "/opt/demo/bin", scope.get("ROOT") == .Some("/opt/demo")
```

Supported forms: `$VAR`, `${VAR}`, `$$`, `\$` (and the general backslash-run
rule), `${VAR:-default}`, `${VAR-default}`, `${VAR:=default}`,
`${VAR=default}`, `${VAR:?msg}`, `${VAR?msg}`, `${VAR:+alt}`, `${VAR+alt}`,
and `${VAR:default}` (colon alone behaves like `:-`). Nested expansions are
bounded by `ExpandOptions` (`max_depth` capped at `MAX_DEPTH`, input/output
bytes, assignment count and bytes). Unselected operands are not evaluated,
but their nested `${...}` structure is still validated. `rs-env` itself
supports only the colon forms plus `:`-alone; the plain `-`, `=`, `?`, `+`
forms and `:+` are additions here, following POSIX shell semantics (colon
forms trigger on unset *or empty*; plain forms only on unset).

**Preview edits and render a script.** `EnvDiff` applies to the target
platform of the supplied `Environment` and renders scripts for `sh`, Bash,
Zsh, Fish, PowerShell 7.5+, and Nushell. `EnvDiff.diff`
computes the edits that turn one environment into another.

```blood
let base = Environment.new(.Unix)
base.insert("PATH", "/usr/bin")?
let diff = EnvDiff.new()
diff.path_prepend("PATH", "/opt/demo/bin")?
diff.apply(base)?.path()   // .Some("/opt/demo/bin:/usr/bin")
diff.render(.Sh)?          // export PATH='/opt/demo/bin'"${PATH:+:${PATH}}"
```

`EnvChange.PathRemove` / `EnvDiff.path_remove` (an addition over `rs-env`)
removes every field matching an entry when applied; rendering emits a
runtime filter over the current value (a POSIX shell loop, a Fish list
comprehension, or a PowerShell/Nushell split-filter-join pipeline), since
the current value is not known at render time.

**Read the process only on request.** `get_var` / `has_var` are the only
process-environment readers; both need `std.sys.Env` and fail with
`InvalidKey` for an empty key or one containing `=` or NUL (a deliberate
difference from `rs-env`, which folds those into `None`/`false`). In tests,
provide `std.sys.Env.Test` and steer it with `std.sys.Env.Test.set`.

## Security notes

- Expansion is bounded in depth, input and output bytes, and assignments
  (counted including empty ones, charged by key plus value length).
- `EnvError.describe` redacts caller keys, values, and messages; read the
  structured payload with `EnvError.kind()` only at destinations authorised
  to receive caller data.
- PATH entries are rejected when empty, containing NUL, containing a
  newline, or containing the target platform's separator (the newline rule
  is stricter than `rs-env`).
- Nushell rendering escapes control characters, U+2028/U+2029, and bidi
  controls as `\u{...}`; a Nushell diff whose keys differ only in ASCII
  case fails with `NushellKeyCollision`.
- Rendered scripts contain the actual values being set and are not safe to
  log. Values are ordinary heap strings that cannot be zeroized on drop;
  do not route secrets through templates, scripts, or error messages that
  outlive their scope when residual memory matters. Authorize keys and
  directories before sourcing a script; for a child process, prefer
  applying the diff to an explicit base and passing the result to the
  child.

## Test

```sh
blood test
blood check
blood lint
```

## Licence

MIT — see the repository `LICENSE.md`.
