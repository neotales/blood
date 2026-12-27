# neotales.os.env recipes

## Safe mutation versus unsafe mutation

This package is pure Blood. It has no C sources and no `ffi:` block in `package.blood`, so consumers never need `allow_ffi: true` for it.

| Operation | Where | Touches the real process environment? | Visible to children and C libraries? |
| --- | --- | --- | --- |
| `Environment.insert`, `remove`, `clear` | `neotales.os.env` | No, edits one in-memory `Environment` value | No |
| `ProcessEnv.set_var`, `unset_var` | `neotales.os.env` | No, edits a lazy copy-on-write view | No |
| `MutableEnv.set`, `unset`, free `set_var`, `unset_var` | `neotales.os.env` | No, edits the provided `MutableEnv` view behind a mutex | No |
| `unsafe_set_var`, `unsafe_unset_var`, `unsafe_get_var` | `neotales.os.env.unsafe` | Yes, calls `setenv`/`unsetenv`/`getenv` on Unix and the `W` APIs on Windows | Yes |

Why the split exists:

- Thread safety: the C `setenv` family mutates process-global state that other threads and C libraries may read concurrently. The in-memory `MutableEnv` layers hold state behind `Shared<Mutex<...>>`, so concurrent Blood callers are serialized. No mutex can make direct C mutation safe against code that bypasses this package.
- Capability isolation: a pure consumer can depend on `neotales.os.env` without granting FFI. Only a root that intentionally wires `neotales.os.env.unsafe.Sys` pays for, and audits, the FFI surface.
- Purity and testability: `Environment`, `EnvDiff`, and `expand` are deterministic functions of their inputs. Tests can construct a `Platform.Unix` environment on any host and assert exact PATH strings.

Rule of thumb: pass an explicit environment to a child (`neotales.exec.Command.env(...)`) or keep a `MutableEnv` view. Reach for `neotales.os.env.unsafe` only at single-threaded startup, when a C library genuinely reads `getenv`.

Note the reader split too: free `get_var` and `has_var` in this package read `std.sys.Env` (the process snapshot). After `set_var` on a `MutableEnv` view, read back through `MutableEnv.get` or `MutableEnv.has`, not the free readers, or you will see the stale process value.

## Build an environment and look values up

```blood
let env = neotales.os.env.Environment.new(.Unix)
env.insert("ROOT", "/opt/demo")?
assert env.get("ROOT") == .Some("/opt/demo")
assert env.get("MISSING") == .None
assert env.has("ROOT")
assert env.entries() == [("ROOT", "/opt/demo")]
let previous = env.insert("ROOT", "/opt/other")?
assert previous == .Some("/opt/demo")
assert env.remove("ROOT") == .Some("/opt/other")
```

Updating a key keeps its original spelling and position. On `.Windows`, keys compare without ASCII case, so `Path` and `PATH` are the same binding. `insert` fails with `EnvError` for an empty key, a key containing `=` or NUL, or a value containing NUL.

## Manipulate PATH

```blood
let env = neotales.os.env.Environment.new(.Unix)
env.insert("PATH", "/usr/bin:/bin")?
assert env.split_path() == ["/usr/bin", "/bin"]
assert env.prepend_path("/opt/demo/bin")?
assert env.append_path("/opt/demo/sbin")?
assert env.path() == .Some("/opt/demo/bin:/usr/bin:/bin:/opt/demo/sbin")
assert env.has_path("/usr/bin")
assert env.prepend_path("/opt/demo/bin") == false
assert env.remove_path("/bin")?
assert env.path() == .Some("/opt/demo/bin:/usr/bin:/opt/demo/sbin")
```

`prepend_path` returns `false` when the entry already matches the first entry, and `append_path` returns `false` when it matches the last entry. Entries that are empty, contain the platform separator, contain a newline, or contain NUL fail with `EnvError`. Removing the last field leaves `PATH` present with an empty value.

Pure helpers take the raw string and an explicit platform, which is handy in tests:

```blood
assert neotales.os.env.split_path("a:b", .Unix) == ["a", "b"]
assert neotales.os.env.Platform.Windows.path_separator() == ";"
assert neotales.os.env.Platform.host().path_key() == "PATH"
```

## Expand templates

```blood
let env = neotales.os.env.Environment.new(.Unix)
env.insert("ROOT", "/opt/demo")?
env.insert("EMPTY", "")?
assert neotales.os.env.expand(r#"$ROOT/bin"#, env)? == "/opt/demo/bin"
assert neotales.os.env.expand(r#"${MISSING:-fallback}"#, env)? == "fallback"
assert neotales.os.env.expand(r#"${EMPTY:-fallback}"#, env)? == "fallback"
assert neotales.os.env.expand(r#"${EMPTY-fallback}"#, env)? == ""
assert neotales.os.env.expand(r#"${ROOT:+set}"#, env)? == "set"
assert neotales.os.env.expand(r#"$$"#, env)? == "$"
```

Operators: `:-` and `-` pick a default (colon also treats empty as missing), `:=` and `=` assign, `:?` and `?` fail with `Required`, and `:+` and `+` pick alternate text. `expand` discards assignments made during expansion. Use `ExpandOptions.expand_in` to keep them in a caller-supplied scope:

```blood
let opts = neotales.os.env.ExpandOptions.new()
let env = neotales.os.env.Environment.new(.Unix)
assert opts.expand_in(r#"${NEW:=made}"#, mut env)? == "made"
assert env.get("NEW") == .Some("made")
```

Without a command runner, `$(...)` stays literal. With a runner (`expand_with_command` or `expand_in_with_command`), the first word is the program name and the remaining expanded words are its arguments. This package spawns no process itself: authorize the program and enforce your own timeout and capture limits in the runner. Windows `%NAME%` expansion is off by default; enable it with `ExpandOptions.with_windows_percent(true)`.

## Diff two environments

```blood
let before = neotales.os.env.Environment.new(.Unix)
before.insert("A", "1")?
before.insert("B", "2")?
before.insert("C", "3")?
let after = neotales.os.env.Environment.new(.Unix)
after.insert("A", "1")?
after.insert("B", "changed")?
after.insert("D", "4")?
let diff = neotales.os.env.EnvDiff.diff(before, after)?
assert diff.apply(before)?.entries() == after.entries()
```

`EnvDiff.diff` emits sets for new or changed keys and unsets for removed keys. Applying the result restores bindings and key spellings, but not the position of a key whose order changed. `reverse(diff, base)` computes the edits that undo a diff against a known base.

## Build a diff by hand and render it for a shell profile

```blood
let diff = neotales.os.env.EnvDiff.new()
diff.set("APP_MODE", "prod")?
diff.unset("LEGACY")?
diff.path_prepend("PATH", "/opt/demo/bin")?
diff.path_append("PATH", "/opt/demo/sbin")?
diff.path_remove("PATH", "/old/bin")?
let bash = diff.render(.Bash)?
let fish = diff.render(.Fish)?
let pwsh = diff.render_for(.PowerShell, .Windows)?
```

`render` validates PATH entries against the host platform family. `render_for` takes an explicit target platform, which matters for PowerShell and Nushell PATH edits. POSIX shells and Fish always reject `:` in a PATH entry. Rendered scripts contain the actual values being set, so do not log them.

Shell names accepted by `Shell.parse` and `parse_shell`: `sh`, `bash`, `zsh`, `fish`, `powershell` (also `pwsh`), and `nushell` (also `nu`), ignoring ASCII case.

## Snapshot the process environment

```blood
provide { std.sys.Host } {
    let snap = neotales.os.env.process_environment_snapshot()
    assert snap.platform() == neotales.os.env.Platform.host()
}
```

`ProcessEnv.new()` takes no snapshot until the first write. Reads pass through to `std.sys.Env` until then. Entries whose key or value is not valid UTF-8 cannot be represented in an `Environment`; `vars` fails for them and `vars_lossy` omits them (see [reference](reference.md)).

## Choose the right tool

| Need | Use |
| --- | --- |
| Test PATH logic on any host | `Environment.new(.Unix)` or `.Windows`, `split_path` free helper |
| Pass different variables to one child | `neotales.exec.Command.env(...)` per command |
| Thread-safe in-process view for Blood code | `MutableEnv.Live` or `MutableEnv.FromEnv(...)` |
| Emit `.bashrc`, profile, or PowerShell lines | `EnvDiff.render(...)` or `render_for(...)` |
| Let a C library see a variable via `getenv` | `neotales.os.env.unsafe` (see its docs) |
