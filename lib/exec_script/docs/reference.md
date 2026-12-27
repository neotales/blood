# neotales.exec_script reference

Namespace: `neotales.exec_script`. Dependencies: `neotales.dotenv` (capability `.Random`), `neotales.os.env` (`.Env`), `neotales.exec` (`.Clock`, `.Env`, `.Fs`, `.Process`, `.Scheduler`, `.Stdio`).

## Runner

`Runner.new()`, builders `cwd(dir)`, `env(key, value)`, `env_clear()`, `arg(argument)`, `args(arguments)`, `timeout_ms(ms)`, `no_timeout()`, `max_output_bytes(limit)`, `max_loop_iterations(limit)`, inspection `get_timeout_ms(runner)`, static `Runner.parse(source) fails { ScriptError }`, execution `output(source)` and `run(source)` (need `std.sys.Fs`, `std.sys.Env`, `std.sys.Process`; fail with `ScriptError`).

Constants: `DEFAULT_TIMEOUT_MS`, `MAX_PATTERN_BYTES`, `MAX_WALK_VISITS`.

## ScriptOutput

`ScriptOutput.new()`, `is_ok()`, `text()`, `lines()`, `error_text()`, `error_lines()`.

## Parsing and AST

Free functions: `lex(source) -> Vec<Token> fails { ScriptError }`, `parse_script(source) -> Script fails { ScriptError }`, `Script.parse(source)`, `eval_arith(expr, vars)`, `eval_arith_plain(expr)`.

AST types: `Script` (`Script.statements(script) -> Vec<List>`), `List`, `ListOp`, `Pipeline`, `Stage`, `StageKind`, `SimpleCommand`, `Word` (`Word.empty()`, `Word.literal(word)`, `Word.is_plain(word, text)`, `Word.literal_word(text)`), `WordPart`, `Redirect`, `RedirectKind`, `Condition`, `IfExpr`, `IfBranch`, `ForExpr`, `ForSource`, `WhileExpr`, `SwitchExpr`, `SwitchArm`, `TryExpr`, `CatchArm`, `VarOp`.

Constant: `MAX_AST_NODES`.

## Tokens and errors

`Token` enum from `lex`. `ScriptError` enum with `ScriptError.describe(err)`; variants include arithmetic, runtime, and parse failures named in the language guide (for example `ArithmeticError` and `RuntimeError`). Treat `describe` output as the log-safe form.

Builtin constants: `MAX_DOTENV_BYTES`, `MAX_PRINTF_WIDTH`.

## Execution model

Resolution order per command: language builtins, then an external executable on the script effective `PATH` (launched directly, not through a shell), then an in-process fallback (`echo`, `print`, `printf`, `cat`, `which`, `mkdir`, `rm`, `cp`, `mv`, `touch`, `sleep`), otherwise status 127. Timeout, cwd, and environment come from the `Runner`. Full syntax: [`.vrun` language guide](vrun-guide.md).

## Not supported

- POSIX shell compatibility beyond what the guide documents, and no sandbox: a script can run any program resolvable on its effective `PATH` with its configured environment.
- Recursive `**` glob patterns.
- `$EXITCODE` without the underscore. The spelling is `$EXIT_CODE`.
