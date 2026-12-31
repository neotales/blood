# neotales.exec_script reference

Namespace: `neotales.exec_script`. Dependencies: `neotales.dotenv` (capability `.Random`), `neotales.os.env` (`.Env`), `neotales.exec` (`.Clock`, `.Env`, `.Fs`, `.Process`, `.Scheduler`, `.Stdio`).

Script syntax is the VaelShell (`vsh`) subset documented in the [language guide](vrun-guide.md); the legacy `.vrun` syntax (bare `NAME=value` assignments, `$?`/`$1`/`$@`, `$((...))`, `elif`/`elseif`, `set -e`, `test`/`[`, `shift`, `:`) was removed.

## Runner

`Runner.new()`, builders `cwd(dir)`, `env(key, value)`, `env_clear()`, `arg(argument)`, `args(arguments)`, `timeout_ms(ms)`, `no_timeout()`, `max_output_bytes(limit)`, `max_loop_iterations(limit)`, inspection `get_timeout_ms(runner)`, static `Runner.parse(source) fails { ScriptError }`, execution `output(source)` and `run(source)` (need `std.sys.Fs`, `std.sys.Env`, `std.sys.Process`; fail with `ScriptError`). Positional arguments are visible to scripts as `$args` (with `$args[i]` indexing); there are no `$1`/`$#`/`$@` forms.

Constants: `DEFAULT_TIMEOUT_MS`, `MAX_PATTERN_BYTES`, `MAX_WALK_VISITS`.

## ScriptOutput

`ScriptOutput.new()`, `is_ok()`, `text()`, `lines()`, `error_text()`, `error_lines()`.

## Parsing and AST

Free functions: `lex(source) -> Vec<Token> fails { ScriptError }`, `parse_script(source) -> Script fails { ScriptError }`, `Script.parse(source)`, `eval_arith(expr, vars)`, `eval_arith_plain(expr)`.

AST types: `Script` (`Script.statements(script) -> Vec<List>`), `List`, `ListOp`, `Pipeline`, `Stage`, `StageKind` (including `Decl`, `Assign`, `ExportAssign`), `DeclExpr`, `DeclKind` (`Let`/`Var`/`Const`/`Walrus`), `AssignExpr`, `SimpleCommand`, `Word` (`Word.empty()`, `Word.literal(word)`, `Word.is_plain(word, text)`, `Word.literal_word(text)`), `WordPart` (no arithmetic variant; `$(...)` is `CmdSub`), `Redirect` (with `strip_tabs` for `<<-` heredocs), `RedirectKind`, `Condition`, `IfExpr`, `IfBranch`, `ForExpr` (with optional `index_var`), `ForSource` (`Range`/`ListLiteral`/`Args`/`CmdLines`), `WhileExpr`, `SwitchExpr`, `SwitchArm`, `TryExpr`, `CatchArm` (`var` binding name, empty for bare `catch`), `VarOp`.

Constant: `MAX_AST_NODES`.

## Tokens and errors

`Token` enum from `lex` (the `Heredoc` token carries `strip_tabs`). `ScriptError` enum with `ScriptError.describe(err)`; variants include arithmetic, runtime, and parse failures named in the language guide (for example `ArithmeticError` and `RuntimeError`). Treat `describe` output as the log-safe form.

Builtin constants: `MAX_DOTENV_BYTES`, `MAX_PRINTF_WIDTH`.

## Execution model

Resolution order per command: language builtins (`cd`, `pwd`, `cwd`, `pushd`, `popd`, `export`, `unset`, `true`, `false`, `dotenv`, `exit`, `print`, `println`, `eprint`, `eprintln`, the `is-*`/`path-exists`/`exists` predicates, `read-file`, `glob`), then an external executable on the script effective `PATH` (launched directly, not through a shell), then an in-process fallback (`echo`, `printf`, `cat`, `which`, `mkdir`, `rm`, `cp`, `mv`, `touch`, `sleep`, `ls`, `stat`, `head`, `tail`, `wc`, `grep`, `basename`, `dirname`, `tee`, `env`, `sort`, `join`, `tr`, `rmdir`, `ln`, `nohup` — 26 portable utilities in total), otherwise status 127. Fallback file reads use the bounded `MAX_SCRIPT_READ_BYTES` reader and fallback output goes through the `max_output_bytes` capture, so no fallback buffers an unbounded file or bypasses the output cap. Timeout, cwd, and environment come from the `Runner`; script locals (`let`/`var`/`const`) shadow the environment for `$NAME`, while `$env.NAME` reads only the environment. Full syntax: [language guide](vrun-guide.md).

## Not supported

- POSIX shell compatibility beyond what the guide documents, and no sandbox: a script can run any program resolvable on its effective `PATH` with its configured environment.
- Recursive `**` glob patterns, user-defined functions, and the legacy `.vrun` spellings (`$?`, `$EXIT_CODE`, `$VAEL_*`, `$((...))`, bare `NAME=value`, `elif`/`elseif`, `set`, `shift`, `test`, `[`, `:`).
