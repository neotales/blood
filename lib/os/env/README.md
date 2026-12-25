# neotales.os.env

Expand environment templates and build PATH and shell edits without changing
the parent process (the startup-only `unsafe_*` OS mutators in §7a are
the one deliberate exception). A faithful Blood port of
[`neotales-env`](https://github.com/neotales/rs-env) (zero external
dependencies; Blood `std` only), with a few documented additions described
below.

## Install

This package lives at `lib/os/env` in the `neotales/blood` workspace
(`package.blood` declares `neotales.os.env` 0.1.0). Consume it from another Blood
project with:

```sh
blood pkg add github:neotales/blood@v0.1.0 --path lib/os/env
```

All symbols live in the `neotales.os.env` namespace. The examples below are written as a
consumer in another namespace would write them.

## Examples

### 1. Expand against an explicit `Environment`

Plain `expand` reads its `scope` argument but discards any `:=` assignments
made while expanding; it never reads the process environment, and `$(...)`
stays literal (no command execution — supply a runner to evaluate it, §3a).
A missing name expands to an empty string unless the template supplies a
default.

```blood
pub fn bin_dir() -> str fails { neotales.os.env.EnvError } {
    let scope = neotales.os.env.Environment.new(.Unix)
    scope.insert("ROOT", "/opt/demo")?
    let bin = neotales.os.env.expand(r#"${ROOT}/bin"#, scope)?
    let fallback = neotales.os.env.expand(r#"${MISSING:-/opt/demo}/bin"#, scope)?
    let both = "${bin}:${fallback}"
    both
}
// bin_dir()? == "/opt/demo/bin:/opt/demo/bin"
```

### 2. Expand from an explicit lookup

`expand_with` borrows values from your lookup closure instead of an
`Environment`. Missing names expand to empty text unless a default applies.

```blood
pub fn from_lookup() -> str fails { neotales.os.env.EnvError } {
    neotales.os.env.expand_with(r#"$ROOT/bin"#, { name => if name == "ROOT" { .Some("/opt/demo") } else { .None } })?
}
// from_lookup()? == "/opt/demo/bin"
```

### 3. Keep assignments across calls with `expand_in`

Use `ExpandOptions.expand_in` when `:=`/`=` assignments should survive
across calls — pass the scope by `mut` reference. Assignments made before a
later failure in the same template are kept. Options are immutable values:
chain a `with_*` builder to tighten a limit (`with_max_depth` is capped at
`MAX_DEPTH`, 128).

```blood
pub fn persistent() -> (str, Option<str>) fails { neotales.os.env.EnvError } {
    let scope = neotales.os.env.Environment.new(.Unix)
    let opts = neotales.os.env.ExpandOptions.new().with_max_depth(4)
    let bin = opts.expand_in(r#"${ROOT:=/opt/demo}/bin"#, mut scope)?
    let lib = opts.expand_in(r#"$ROOT/lib"#, mut scope)?
    bin = "${bin} ${lib}"
    (bin, scope.get("ROOT"))
}
// persistent()? == ("/opt/demo/bin /opt/demo/lib", .Some("/opt/demo"))
```

Supported forms:

- `$VAR`
- `${VAR}`
- `$$`
- `\$` (and the general backslash-run rule)
- `${VAR:-default}`
- `${VAR-default}`
- `${VAR:=default}`
- `${VAR=default}`
- `${VAR:?msg}`
- `${VAR?msg}`
- `${VAR:+alt}`
- `${VAR+alt}`
- `${VAR:default}` (colon alone behaves like `:-`)
- `%VAR%` and `%%` (only with `with_windows_percent(true)`; §3a)
- `$(program args...)` (only with a command runner; §3a)

Nested expansions are
bounded by `ExpandOptions` (`max_depth` capped at `MAX_DEPTH`, input/output
bytes, assignment count and bytes). Unselected operands are not evaluated,
but their nested `${...}` structure is still validated. `rs-env` itself
supports only the colon forms plus `:`-alone; the plain `-`, `=`, `?`, `+`
forms and `:+` are additions here, following POSIX shell semantics (colon
forms trigger on unset *or empty*; plain forms only on unset).

### 3a. Windows `%NAME%` references and `$(...)` command substitution

`with_windows_percent(true)` (off by default, as in `rs-env`;
`with_windows_variables` is an alias) enables `%NAME%` lookup from the same
scope and `%%` for one literal `%`. A missing closing `%` or a name outside
`[A-Za-z_][A-Za-z0-9_]*` fails with `Syntax` (`MissingClosingPercent` /
`InvalidPercentName`) at the opening `%`; output is checked against
`max_output_bytes` like any other expansion, and an unselected operand's
percent text is not checked.

Command substitution is evaluated only when you supply a runner to
`expand_with_command(template, scope, run_cmd)` (assignments discarded, as
in plain `expand`) or `expand_in_with_command(template, mut scope, run_cmd)`
(assignments kept). The runner receives the first word as the program name
and the remaining words as arguments — unquoted ASCII whitespace separates
words, single quotes are literal, double quotes allow expansion and `\"`,
`\\`, `\$` escapes, and an unquoted backslash quotes the next character.
Expanded values are not re-split and the runner's text is inserted
literally. The whole substitution — nested commands and even unselected
operands' references — is validated before any runner runs, so a malformed
later word (unmatched quote, dangling escape, empty `$( )`, invalid name or
percent reference) fails with `Syntax` and calls nothing. `max_commands`
(default 32, reserved before a command's arguments expand so nested calls
count) and `max_command_args` (default 1024 total words, empty arguments
counted) fail with `LimitExceeded` (`Commands` / `CommandArgs`). Command
word buffers (and nested brace-operand frames) are additionally bounded by
the live remaining output budget — the bytes still available under
`max_output_bytes` after the output built so far — so a command's argument
scratch cannot amplify to `max_command_args * max_output_bytes`; the
runner's returned text is then charged against the same budget as output.
In Blood
the runner's error type is the forwarded parameter `E`, so instantiate with
`<EnvError>`; a runner that fails (conventionally with `CommandFailed`)
propagates its error. Without a runner, plain expansion keeps `$(...)`
byte-for-byte literal, including references inside it. This crate spawns no
process: if your runner does, authorize the program and arguments and
enforce your own time and capture limits.

```blood
pub fn percent_and_command() -> str fails { neotales.os.env.EnvError } {
    let scope = neotales.os.env.Environment.new(.Unix)
    scope.insert("ROOT", "/opt/demo")?
    let opts = neotales.os.env.ExpandOptions.new().with_windows_percent(true).with_max_commands(4)
    let pct = opts.expand_in(r#"%ROOT%/bin %%"#, mut scope)?
    let joined = opts.expand_in_with_command<neotales.os.env.EnvError>(r#"$(join "$ROOT" 'a b')"#, mut scope, { program, args => "${program}:${args[0]}:${args[1]}" })?
    "${pct} ${joined}"
}
// percent_and_command()? == "/opt/demo/bin % join:/opt/demo:a b"
```

### 4. Edit PATH on a platform-aware `Environment`

`Environment` is insertion-ordered and platform-aware: on Windows, keys
compare ASCII case-insensitively (the first spelling of a key is kept) and
PATH entries separate on `;`; on Unix everything is exact with `:`. The
`prepend_path`/`append_path` helpers report `false` only when the new entry
already matches the first/last entry — they are not a general dedup.

```blood
pub fn path_demo() -> Option<str> fails { neotales.os.env.EnvError } {
    let base = neotales.os.env.Environment.new(.Unix)
    base.insert("PATH", "/usr/bin")?
    base.prepend_path("/opt/demo/bin")?
    base.append_path("/opt/tools")?
    base.remove_path("/usr/bin")?
    base.path()
}
// path_demo()? == .Some("/opt/demo/bin:/opt/tools")
```

### 5. Preview edits with `EnvDiff`, then apply or render

`EnvDiff` records checked edits separately, so you can apply them to an
explicit base environment (the input is unchanged; `apply_to` mutates in
place and validates all PATH entries before editing anything) or render a
script for `sh`, Bash, Zsh, Fish, PowerShell 7.5+, or Nushell. `diff`
records the edits that turn one environment into another.

```blood
pub fn diff_demo() -> str fails { neotales.os.env.EnvError } {
    let base = neotales.os.env.Environment.new(.Unix)
    base.insert("PATH", "/usr/bin")?
    let diff = neotales.os.env.EnvDiff.new()
    diff.set("DEMO_HOME", "/opt/demo")?
    diff.path_prepend("PATH", "/opt/demo/bin")?
    diff.path_remove("PATH", "/usr/bin")?
    let applied = diff.apply(base)?
    assert applied.path() == .Some("/opt/demo/bin")
    diff.render(.Sh)?
}
// diff_demo()? contains "export DEMO_HOME='/opt/demo'" and a PATH prepend
```

`EnvChange.PathRemove` / `EnvDiff.path_remove` (an addition over `rs-env`)
removes every field matching an entry when applied; rendering emits a
runtime filter over the current value, since the current value is not
known at render time. In every dialect an unset key stays unset (mirroring
`apply`'s no-op): POSIX shells run a `while`/`case` loop guarded by
`${KEY+y}` that preserves leading, interior, and trailing empty fields
and uses key-derived temporary names (cleaned up with `unset -v`); Fish
guards with `set -q` and prints survivors with `printf` (so `-n`-like
entries are data, not flags); PowerShell guards with `Test-Path` and
compares with `-cne` for a Unix target (`-ne` on Windows); Nushell guards
with `if not (...? | is-empty)` and branches on `list` vs string for a
`PATH` key (other keys are separator-joined strings). Use
`render_for(shell, platform)` when the receiving platform is known but
is not this host.

### 6. Read the process environment only on request

`get_var` / `has_var` read the process environment directly (as does the
lazy snapshot in §7); both need
`std.sys.Env` and fail with `InvalidKey` for an empty key or one containing
`=` or NUL (a deliberate difference from `rs-env`, which folds those into
`None`/`false`). Two strict readers distinguish what `get_var` folds
together. `try_get_var(key)` returns `.None` only for a missing binding and
fails with `NonUnicode { target: .Value }` when the binding's raw bytes are
not UTF-8. `has_var` decides presence on the raw bytes
(`std.os.env_bytes`), so a non-UTF-8 binding still counts as present even
though `get_var` returns `.None` for it. `vars()` returns every binding as
`(key, value)` pairs in OS order (first duplicate wins, later duplicates
ignored uninspected) and fails with `NonUnicode` (key or value) on the
first such pair among the entries it sees. It is built on
`std.sys.Env.snapshot().entries_bytes()`, and that snapshot already
skips entries violating OS key/value invariants (empty key, `=` in key,
embedded NUL) before the reader sees them — so a Windows `=C:=...`
per-drive pseudo-variable (omitted by `std.sys.Env` for its empty key)
can never trigger `InvalidKey` here, and neither can a NUL-bearing pair.
`vars_lossy()` instead skips pairs it cannot represent without recording
their key — so the first *representable* duplicate wins — and preserves
empty values. `process_environment_snapshot()` returns the same
representable bindings as an `Environment`. In tests, provide
`std.sys.Env.Test` and steer it with
`std.sys.Env.Test.set` (or `set_bytes` for non-UTF-8 values). Any other
shell name is rejected by `parse_shell`/`Shell.parse` without echoing the
input.

```blood
pub fn demo_home() -> Option<str> needs { std.sys.Env } fails { neotales.os.env.EnvError } {
    neotales.os.env.get_var("DEMO_HOME")?
}

pub fn shell_for(name: str) -> neotales.os.env.Shell fails { neotales.os.env.ParseShellError } {
    neotales.os.env.parse_shell(name)?
}

test "process access goes through env only" {
    provide { std.sys.Env.Test } {
        std.sys.Env.Test.set("DEMO_HOME", "/opt/demo")
        assert demo_home()? == .Some("/opt/demo")
        assert neotales.os.env.has_var("DEMO_HOME")? == true
        assert neotales.os.env.get_var("DEMO_MISSING")? == .None
        assert neotales.os.env.try_get_var("DEMO_HOME")? == .Some("/opt/demo")
        assert neotales.os.env.vars()? == [("DEMO_HOME", "/opt/demo")]
        assert neotales.os.env.vars_lossy() == [("DEMO_HOME", "/opt/demo")]
        assert shell_for("PwSh")? == .PowerShell
    }
}
```

### 7. Mutate a copy-on-write view, never the process

`std.sys.Env` is read-only, so this package offers in-process mutation
that never touches the real environment — `ProcessEnv` writes,
`MutableEnv.set_var`/`unset_var` (and `MutableEnv.set`/`unset`), and
`Environment.insert`/`remove` are all **in-memory only** and never call
any OS environment API (see §7a for the only exceptions). `ProcessEnv` is lazy: reads go
straight to `std.sys.Env` until the first `set_var`/`unset_var` snapshots
the process bindings into a private `Environment` (first occurrence wins
on duplicate keys); `is_cloned()` reports whether that snapshot has been
taken, and rejected writes (invalid key, NUL value) do not take it. Take
the mutated view with `snapshot()` and pass it to `expand`, `EnvDiff.apply`,
or a child process command.

Non-UTF-8 bindings: `Environment` stores `str` only, so a binding whose
raw value is not valid UTF-8 cannot be represented in the snapshot. The
view remembers such keys separately, so `has_var` stays `true` across
the lazy clone and `unset_var` reports and removes them, and `set_var`
on such a key replaces the raw binding with text. But `get_var` returns
`.None` for them before and after cloning (as `std.sys.Env.var` does),
and `vars`/`snapshot` omit them.

```blood
pub fn child_env() -> neotales.os.env.Environment needs { std.sys.Env } fails { neotales.os.env.EnvError } {
    let proc = neotales.os.env.ProcessEnv.new()
    // proc.is_cloned() == false here; reads hit std.sys.Env directly
    proc.set_var("APP_MODE", "dev")?
    proc.unset_var("LEGACY")?
    // proc.is_cloned() == true here; proc.snapshot() is the mutated copy
    proc.snapshot()
}
```

For shared, ergonomic state, provide the `MutableEnv` service instead:
a `ProcessEnv` behind a `Shared<Mutex<...>>`, so concurrent callers are
serialized. It is a plain (not `shareable`) service because the `Live`
layer snapshots lazily from `std.sys.Env`, which is not shareable; the
free `get_var`/`has_var` keep their `needs { std.sys.Env }` meaning, while
the free `set_var`/`unset_var` helpers and `MutableEnv.get`/`has`/`set`/
`unset`/`vars`/`snapshot` operate on the provided view. Beware the
asymmetry: after free `set_var("K", "v")`, a free `get_var("K")` still
returns the stale process value — read the view back through
`MutableEnv.get`/`has`. `MutableEnv.FromEnv` starts from an explicit
`Environment`, never consults `std.sys.Env`, and declares no `needs`.
Each `provide` gets a fresh view, so scopes are isolated.

```blood
pub fn mode() -> Option<str> needs { neotales.os.env.MutableEnv } fails { neotales.os.env.EnvError } {
    neotales.os.env.MutableEnv.get("APP_MODE")?
}

pub fn configure() -> bool needs { neotales.os.env.MutableEnv } fails { neotales.os.env.EnvError } {
    neotales.os.env.set_var("APP_MODE", "dev")?
    neotales.os.env.unset_var("LEGACY")?
    true
}

test "mutable env service" {
    provide { std.sys.Env.Fixed(std.sys.EnvMap.from([("APP_MODE", "prod")])?), neotales.os.env.MutableEnv.Live } {
        neotales.os.env.set_var("APP_MODE", "dev")?
        assert neotales.os.env.MutableEnv.has("APP_MODE")?
        assert mode()? == .Some("dev")
        assert std.sys.Env.var("APP_MODE") == .Some("prod")
    }
}
```

### 7a. Mutate the real OS environment with `unsafe_*` (startup only)

For the rare case where the *actual* process environment must change —
so external C libraries, later `getenv` calls, or child processes
observe it — `unsafe_set_var(key, value)`, `unsafe_unset_var(key)`, and
`unsafe_get_var(key)` call the real OS APIs (`setenv`/`unsetenv`/`getenv`
on Unix, `SetEnvironmentVariableW`/`GetEnvironmentVariableW` on Windows)
through tiny lock-serialized C shims (`c/env_os_unix.c`,
`c/env_os_win.c`). All `unsafe_*` calls are serialized by an internal
process-wide lock: an exclusive `pthread_mutex_t` on Unix (every
operation), and an `SRWLOCK` on Windows (exclusive for writes, shared
for reads; the OS environment block is also locked internally), and
`unsafe_get_var` copies the value out while holding the lock. They are
prefixed `unsafe_` because on POSIX `setenv`/`unsetenv` mutate the
global `char **environ`, which cannot be synchronized against concurrent
`getenv()` calls in external C libraries or Blood's runtime: call them
only during single-threaded startup, or when no other thread reads the
OS environment. Everywhere else prefer `MutableEnv` (in-memory only,
above) or an explicit child `Command.env(...)`.

```blood
pub fn configure_os() -> Option<str> needs { neotales.os.env.Sys } fails { neotales.os.env.EnvError } {
    neotales.os.env.unsafe_set_var("APP_MODE", "dev")?
    neotales.os.env.unsafe_get_var("APP_MODE")?
}
```

The shims sit behind the `Sys` extern service, wired at an authorized
root with `provide { neotales.os.env.Sys }` (consumers need
`Dep { name: "neotales.os.env", allow_ffi: true }`). Keys and values are
validated in Blood before the FFI call (`InvalidKey` / `NulValue`, as
elsewhere); OS failures surface as the redacted `OsError`.

## API overview

- **Expansion** (`expand.blood`): `expand(template, scope)`,
  `expand_with(template, lookup)`, both `fails { EnvError }`.
  `ExpandOptions` (Copy): `new()`, `with_max_depth`, `with_max_input_bytes`,
  `with_max_output_bytes`, `with_max_assignments`, `with_max_assignment_bytes`,
  `with_windows_percent(enabled)` (alias `with_windows_variables`, matching
  `rs-env`), `with_max_commands`, `with_max_command_args` (each returns
  adjusted options), `expand(template)`, `expand_in(template, mut scope)`,
  and the runner methods `expand_with_command<E>(template, scope, run_cmd)`
  / `expand_in_with_command<E>(template, mut scope, run_cmd)` (instantiate
  `E` as `EnvError`; §3a). Defaults: depth 16, 1 MiB in/out, 1024 assignments,
  1 MiB of assignment bytes, Windows percent off, 32 commands, 1024 command
  arguments. `MAX_DEPTH` is 128.
- **`Environment`** (`environment.blood`): `new(platform)`,
  `with_capacity(platform, capacity)`, `reserve(additional)`, `get`,
  `get_key_value`, `contains_key`/`has`, `insert` (returns the previous
  value, `fails { EnvError }`), `remove`, `len`, `is_empty`, `clear`,
  `entries`, `keys`, `path`, `split_path` (missing/empty PATH yields no
  entries), `has_path`, `prepend_path`, `append_path`, `remove_path` (the
  last three `fail { EnvError }` on an invalid entry), and `platform()`.
- **`Platform`** (`path.blood`): `.Unix`/`.Windows`, `host()` (from
  `std.os.target() is .Windows`),
  `path_separator()`, `path_key()` (`PATH` vs `Path`), `text_eq()`,
  `join_path()`, `split_path()`/`Platform.split_path()` (empty fields are
  preserved), `remove_path_platform()`/`Platform.remove_path()`, and the
  method forms `has_path(raw, entry)`, `prepend_path(raw, entry)`,
  `append_path(raw, entry)`, plus the free helpers
  `split_path(raw, platform)`, `has_path_platform`,
  `prepend_path_platform`, `append_path_platform` (the last two
  `fail { EnvError }`).
- **`EnvDiff`/`EnvChange`** (`diff.blood`): `EnvDiff.new()`, `set`, `unset`,
  `path_prepend`, `path_append`, `path_remove` (all `fail { EnvError }` and
  record nothing on error), `apply(base)` (new environment, input unchanged)
  and `apply_to(mut env)` (in place, atomic on validation failure),
  `changes()`, `len()`, `is_empty()`, `clear()`, `extend(other)` (alias
  `append(other)`), `affected_keys(platform)`, `reverse(base)`,
  `diff(before, after)`, `render(shell)` (host platform) and
  `render_for(shell, platform)`. `EnvChange` is `Set`/`Unset`/`PathPrepend`/
  `PathAppend`/`PathRemove`, each exposing its recorded `key()`.
- **`Shell`** (`shell.blood`): `.Sh`, `.Bash`, `.Zsh`, `.Fish`,
  `.PowerShell`, `.Nushell`; `Shell.parse(name)` (ASCII case-insensitive,
  accepts `pwsh` and `nu`) returns an `Option`, `parse_shell(name)` fails
  `ParseShellError`, and `as_str()`/`name()` return the canonical name.
- **Process** (`process.blood`): `get_var(key)`, `has_var(key)` (presence on
  raw `std.os.env_bytes`, so non-UTF-8 bindings count), `try_get_var(key)`
  (`.None` only when missing; `NonUnicode` on a non-UTF-8 value), `vars()`
  (strict; first duplicate wins) and `vars_lossy()` (skips unrepresentable
  pairs; first representable duplicate wins), `has_path(entry)`, and
  `process_environment_snapshot()`, all `needs { std.sys.Env }`
  (except `vars_lossy` and `has_path`, which cannot fail). `ProcessEnv` (same file):
  lazy copy-on-write view — `new()` (uncloned, no snapshot), `get_var`,
  `has_var`, `has_path`, `set_var`, `unset_var` (first write snapshots the
  raw process bindings, first duplicate wins; non-UTF-8 values stay
  present for `has_var`/`unset_var` but are omitted from `vars`/`snapshot`),
  `vars`, `snapshot`, `is_cloned`, and
  `from_environment(env)` (starts cloned). The process environment is
  never modified.
- **`MutableEnv`** (`mutable_env.blood`): a plain `service` holding a
  `ProcessEnv` behind `Shared<Mutex<...>>`, with ops `get`/`has`/`set`/
  `unset`/`vars`/`snapshot` (the first four `fail { EnvError }`). Layers
  `MutableEnv.Live` (lazy over `std.sys.Env`) and
  `MutableEnv.FromEnv(move initial)` (explicit starting `Environment`, no
  `needs`); `Live` needs `std.sys.Env`. Free helpers `set_var`/`unset_var` take
  `needs { MutableEnv }`; free `get_var`/`has_var` are unchanged. All of
  these — and `Environment.insert`/`remove` — are **in-memory only** and
  never call OS environment APIs.
- **Unsafe OS process environment** (`unsafe_process.blood`): the only
  operations that call the real OS APIs — `unsafe_set_var(key, value)`,
  `unsafe_unset_var(key)` (idempotent for a missing key), and
  `unsafe_get_var(key)` (`.None` when missing, `.Some("")` when empty;
  `NonUnicode` on a non-UTF-8 value), all `needs { Sys }` and
  `fails { EnvError }`, serialized by a process-wide shim lock
  (exclusive `pthread_mutex_t` on Unix; `SRWLOCK` on Windows,
  exclusive for writes and shared for reads). Startup-only; see §7a
  for why `unsafe_`.
- **Errors** (`error.blood`): `EnvError.kind()` returns the structured
  `EnvErrorKind` (`InvalidKey`, `Syntax`, `Required`, `SetFailed`,
  `CommandFailed`, `NulValue`, `InvalidPathEntry`, `NushellKeyCollision`,
  `NonUnicode`, `LimitExceeded`, `OsError` — the redacted failure of an
  `unsafe_*` OS call; `SetFailed` and
  `SyntaxReason.PositionalAssignment` are reserved `rs-env` compatibility
  variants this crate never produces); `EnvError.describe()` and the
  `describe()` of each reason enum (`InvalidKeyReason`,
  `InvalidPathEntryReason`, `SyntaxReason`, `LimitKind`,
  `NonUnicodeTarget`, `ParseShellError`) are redacted one-liners that
  never echo caller keys, values, or messages. Every public type also has
  a redacted hand-written `std.Show` (never `@derive`): errors show their
  `describe()` text, `Environment`/`EnvDiff` show platform/counts only,
  and `EnvChange` shows only the edit kind.

## Security notes

- Expansion is bounded in depth, input and output bytes, and assignments
  (counted including empty ones, charged by key plus value length).
  Command argument scratch and nested brace-operand frames draw on the
  same live remaining-output budget, so transient buffering is bounded by
  `max_output_bytes` in total, not per word or per nesting level.
- Command substitution runs only through the caller's runner (this crate
  spawns nothing); calls are bounded by `max_commands` and total words by
  `max_command_args` (empty arguments counted), and the whole substitution
  is syntax-checked before any runner call. Authorize the program and
  arguments if your runner spawns processes, and enforce time/capture
  limits there — the output limit can only bound the returned text after
  the call.
- `EnvError.describe` redacts caller keys, values, and messages, and the
  `std.Show` impls are likewise redacted; read the structured payload with
  `EnvError.kind()` only at destinations authorised to receive caller data.
  The `OsError` kind carries no key, value, or OS detail at all.
- `unsafe_set_var`/`unsafe_unset_var` mutate the real process
  environment for the whole process (including external C code and
  children); they are serialized among themselves by the shims'
  process-wide lock (exclusive `pthread_mutex_t` on Unix, `SRWLOCK`
  on Windows) but cannot be synchronized against external
  `getenv`/`setenv` callers, so use them only at single-threaded
  startup. `MutableEnv`/`Environment` writes never touch the OS
  environment.
- PATH entries are rejected when empty, containing NUL, containing a
  newline, or containing the target platform's separator (the newline rule
  is stricter than `rs-env`). Empty fields already inside an existing PATH
  value are preserved by edits; on POSIX an empty field means the current
  directory, so treat inherited values accordingly.
- Nushell rendering escapes control characters, U+2028/U+2029, and bidi
  controls as `\u{...}`; a Nushell diff whose keys differ only in ASCII
  case fails with `NushellKeyCollision`. PowerShell single-quoting doubles
  every apostrophe-like character (`'`, U+2018, U+2019, U+201A, U+201B),
  including the last two, which PowerShell also treats as closing quotes.
- Rendered scripts contain the actual values being set and are not safe to
  log. Values are ordinary heap strings that cannot be zeroized on drop;
  do not route secrets through templates, scripts, or error messages that
  outlive their scope when residual memory matters. Authorize keys and
  directories before sourcing a script; for a child process, prefer
  applying the diff to an explicit base and passing the result to the
  child.

## Test

```sh
blood test lib/os/env
blood check lib/os/env
blood lint lib/os/env
```

## Licence

MIT — see the repository `LICENSE.md`.
