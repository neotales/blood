# neotales.exec_script (Blood)

**Language reference:** [`.vrun` guide](docs/vrun-guide.md) — syntax, control flow, redirection, builtins, and portable fallback utilities.

`neotales.exec_script` parses and runs portable command scripts without invoking a
POSIX shell. External programs are started directly; a small set of fallback
utilities runs in-process when no matching executable is found on the script
`PATH`. This is portability plumbing, not a sandbox.

## Host API

Configure a `Runner`, then use `output` to preserve non-zero statuses as data
or `run` to turn them into `ScriptError.RuntimeError`:

```blood
let out = Runner.new()
    .env_clear()
    .cwd("/work")
    .arg("world")
    .output(r#"echo "hello $1""#)?
assert out.is_ok()
assert out.text() == "hello world\n"
```

`.args(["one", "two"])` appends several positional arguments. `.env(key, value)`
adds or overrides one variable; `.env_clear()` removes inherited host
variables. Invalid environment entries (empty/`=`/NUL-containing keys,
NUL-containing values, or read-only runtime names such as `VAEL_OS`) make
`output`/`run` fail with `ScriptError.RuntimeError` before executing, and
error messages never echo variable values. `.max_loop_iterations(n)`,
`.max_output_bytes(n)`, and
`.timeout_ms(ms)` set execution limits. `Runner.parse(source)` validates a
script without executing it.

**Timeouts default to 5 minutes.** The whole script run is bounded by a
script-wide monotonic deadline of `DEFAULT_TIMEOUT_MS` (300,000 ms), so a
hung child or an endless loop fails with `ScriptError.Timeout` instead of
running forever (each external command gets at most the remaining budget).
Read the bound back with `get_timeout_ms()`, change it with
`.timeout_ms(ms)`, or remove it explicitly with `.no_timeout()`
(equivalent to `.timeout_ms(0u64)`):

```blood
assert Runner.new().get_timeout_ms() == 300000u64
let unbounded = Runner.new().no_timeout()
assert unbounded.get_timeout_ms() == 0u64
```

`ScriptOutput` exposes `code`, raw `stdout`/`stderr`, truncation flags,
`is_ok()`, lossy text accessors (`text()`, `error_text()`), and line accessors
(`lines()`, `error_lines()`). `output()` returns it even on a non-zero code;
`run()` fails on that code.

For deterministic tests, provide in-memory services:

```blood
test "portable script" {
    provide { std.sys.MemFs, std.sys.Env.Test, std.sys.Process.Test } {
        std.sys.Fs.make_dir_all("/work")?
        let out = Runner.new().env_clear().cwd("/work")
            .output("echo sample > result.txt\ncat result.txt")?
        assert out.text() == "sample\n"
        assert std.sys.Fs.read_text("/work/result.txt")? == "sample\n"
    }
}
```

`output` and `run` need `{ std.sys.Fs, std.sys.Env, std.sys.Process }`;
`std.sys.Host` is suitable for host execution.

## Feature taste

| `.vrun` feature | Example |
| --- | --- |
| Assignment and expansion | `NAME=world; echo "hello $NAME"` |
| Positional arguments | `printf '%s\n' "$@"` |
| Branch and loops | `if -f input { cat input } else { echo missing }` |
| Pipelines | `cat input | cat` |
| Files and redirection | `echo data > output.txt` |
| Portable fallback | `mkdir -p build; touch build/ready` |

See the [complete `.vrun` guide](docs/vrun-guide.md) for exact supported
syntax and option sets.

## Package

This package is `lib/exec_script` in the `neotales/blood` workspace. It depends
on `neotales.dotenv`, `neotales.os.env`, and `neotales.exec`. In another Blood project:

```sh
blood pkg add github:neotales/blood@v0.1.0 --path lib/exec_script
```

The package is pre-alpha alongside Blood; Blood has no pre-1.0 compatibility
guarantee. Its crypto and TLS packages are unaudited and are not used here.

## Develop

```sh
blood test lib/exec_script
blood check lib/exec_script
blood lint lib/exec_script
```

MIT (see repository `LICENSE.md`).
