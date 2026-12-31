# `exec_script` language guide (VaelShell-aligned)

`exec_script` interprets a portable subset of the VaelShell (`vsh`)
language. Every valid `exec_script` script is valid VaelShell syntax
(plus the short condition aliases `-f`/`-d`/… listed below). The legacy
`.vrun` spellings were removed: bare `NAME=value` assignments, `$?`,
`$EXIT_CODE`, `$0`–`$9`, `$#`, `$@`, `$*`, `shift`, `$VAEL_OS` and
friends, `$((...))`, `elif`/`elseif`, `set -e`/`set +e`, `test`, `[`,
and `:`.

Run scripts through `Runner.output(source)` or `Runner.run(source)` as
shown in the package [README](../README.md).

## Model and portability

Commands resolve in this order:

1. Language builtins (such as `cd`, `print`, `read-file`, and the
   `is-*` predicates).
2. An external executable found on the script's effective `PATH` (or an
   explicit relative/absolute path). It is launched directly, with the
   script's cwd/environment and optional timeout—not through a shell.
3. An in-process portable fallback for `echo`, `printf`, `cat`,
   `which`, `mkdir`, `rm`, `cp`, `mv`, `touch`, `sleep`, `ls`, `stat`,
   `head`, `tail`, `wc`, `grep`, `basename`, `dirname`, `tee`, `env`,
   `sort`, `join`, `tr`, `rmdir`, `ln`, or `nohup` (26 utilities).
4. Otherwise, status 127 and a `command not found` diagnostic.

Therefore, an external `cat` found on `PATH` runs instead of the
fallback; clearing the environment can remove `PATH` and cause the
fallback to be used. Builtin names always take precedence.

## Lexing, quoting, and separators

An optional UTF-8 BOM (`0xEF 0xBB 0xBF`) at offset 0 and an optional
`#!` shebang on line 1 are skipped. Whitespace separates words; `;` and
a newline separate statements. `# ...` and `// ...` line comments (at a
token boundary) and `/* ... */` block comments are supported; an
unterminated block comment is a lex error:

```vsh
#!/usr/bin/env vsh
# A comment        // also a comment
/* block
   comment */
echo first; echo second
```

Single quotes preserve their contents literally. Double-quoted
(`"..."`) and backtick (`` `...` ``) strings span lines and support
interpolation plus the VaelShell escape set: `\n`, `\r`, `\t`, `\a`,
`\b`, `\f`, `\v`, `\e` (ANSI ESC), `\0`, `\\`, `\"`, `\$`, `` \` ``,
`\xHH`, `\uHHHH`, and `\u{...}`. A backslash immediately followed by a
newline joins physical lines:

```vsh
let NAME = 'a $ stays literal'
echo "$NAME"
echo `hello $NAME`
echo "tab\there hex\x41"
echo one \
     two
```

## Variables, assignments, and environment

VaelShell declarations replace bare shell assignments:

| Form | Meaning |
| --- | --- |
| `let NAME = expr` | Immutable local; reassigning it is a `RuntimeError` |
| `var NAME = expr` | Mutable local |
| `const NAME = expr` | Immutable constant; reassigning it is a `RuntimeError` |
| `NAME := expr` | Mutable local (shorthand declaration) |
| `NAME = expr`, `$NAME = expr` | Reassign a mutable local (or an existing environment entry); undeclared/immutable is a `RuntimeError` |
| `export NAME = expr`, `export NAME := expr` | Set a process environment variable |
| `unset NAME` | Remove an environment variable (and any local shadow) |

Per-command environment overrides use the quoted VaelShell form; the
bare `KEY=VAL cmd` form was removed:

```vsh
export GREETING = "hello"
var COLOR = "blue"
COLOR = "red"
"FOO=bar" echo $FOO
unset GREETING
```

Basic forms are `$NAME`, `${NAME}`, `$name.prop`, and `$args[i]`.
Inside commands and double-quoted strings, `$NAME` resolves script
locals first, then falls back to the process environment; `$env.NAME`
reads only the environment. Unset variables expand to an empty string.
Braced parameter operators (all eight POSIX forms) distinguish unset
from empty and operate on the environment/`:=`-assignable names:

| Form | Meaning |
| --- | --- |
| `${V-word}` | `word` only when V is unset |
| `${V:-word}` | `word` when V is unset or empty |
| `${V=word}` | Assign and use `word` only when V is unset |
| `${V:=word}` | Assign and use `word` when V is unset or empty |
| `${V?message}` | Runtime error when V is unset |
| `${V:?message}` | Runtime error when V is unset or empty |
| `${V+word}` | `word` when V is set, including empty |
| `${V:+word}` | `word` when V is set and non-empty |

Operands can themselves contain expansions:

```vsh
unset NAME
echo "${NAME:-guest}"
var EMPTY = ""
echo "${EMPTY-default}|${EMPTY:-default}"
echo "${NAME:=assigned}"
echo "$NAME"
```

Runtime variables: `$LAST_EXIT_CODE` (also `$env.LAST_EXIT_CODE`) is the
most recent completed status; `$PWD` and `$CWD` are the script
directory; `$host.OS` (`linux`, `macos`, `windows`, or `wasm`),
`$host.ARCH` (`x86_64` or `aarch64`), `$host.OS_FAMILY` (`unix` or
`windows`), `$host.EXE_SUFFIX` (empty except `.exe` on Windows), and
`$host.PATH_SEP` (`/` or `\`) are read-only host facts. `$args` is the
positional-argument list passed via `Runner.arg(...)`/`Runner.args(...)`
(`$args[0]`, `for x in $args`). Assigning or declaring a reserved name
(`host`, `env`, `args`, `LAST_EXIT_CODE`, `PWD`, `CWD`) is a
`ScriptError.RuntimeError`.

## Checked integer arithmetic

Arithmetic uses the `$( expr )` form and expression position in
declarations; `$((...))` was removed and is rejected with a parse
error rather than evaluated. Inside `$(...)`, content is arithmetic
only when the whole content lexes as one arithmetic expression whose
operands are integer literals, `$NAME` references, parenthesized
sub-expressions, or known numeric variables (for example
`$(1 + 2 * 3)`, `$($x + 1)`, `$( (a + b) * 2 )` with numeric `a`/`b`);
shell forms such as `$(pwd | cat)`, `$(false || echo ok)`, and
`$(true && echo yes)` run as ordinary command substitutions.
Variables may be referenced as `$NAME`, `${NAME}`, or (in a
validated arithmetic expression) bare names; a missing `$NAME`
reads as zero and a set non-numeric value is an error. Operators, from lower to higher
precedence, are:

| Operators | Meaning |
| --- | --- |
| `||`, `&&` | Logical OR/AND; result is 1 or 0 |
| `|`, `^`, `&` | Bitwise OR, XOR, AND |
| `==`, `!=` | Equality comparisons, result 1 or 0 |
| `<`, `<=`, `>`, `>=` | Relational comparisons, result 1 or 0 |
| `<<`, `>>` | Checked left shift, arithmetic right shift |
| `+`, `-` | Addition, subtraction |
| `*`, `/`, `%` | Multiplication, division, remainder |
| unary `+`, `-`, `!`, `~` | Sign, logical-not, bitwise-not |
| `( ... )` | Grouping |

Division truncates toward zero. Arithmetic overflow, invalid shift
amounts (outside 0–63), and division or remainder by zero produce
`ScriptError.ArithmeticError`; no wrapping is performed.

```vsh
var count = 5
echo $( (count + 3) * 2 )
echo $(10 / 3) $(10 % 3)
let doubled = $count * 2
echo $(1 << 4) $(255 & 15)
echo $(2 < 3 && 4 != 0)
```

## Conditions and control flow

Blocks use braces. Conditions can be `true`/`false`, `!`,
parenthesized conditions, `&&`/`||`, a supported predicate or unary
test, a word comparison, or a pipeline whose status is zero. Word
comparisons support `==`, `!=`, `<`, `<=`, `>`, and `>=`; numeric
integer/decimal operands compare numerically, otherwise operands
compare lexicographically by UTF-8 bytes.

Predicates work in conditions in both command form (`is-file $p`) and
call form (`is-file($p)`), and as standalone builtins returning exit
0/1:

| Predicate | Meaning | Short alias (conditions) |
| --- | --- | --- |
| `path-exists`, `exists` | Path exists (including a dangling symlink) | `-e` |
| `is-file` | Regular file | `-f` |
| `is-dir` | Directory | `-d` |
| `is-symlink` | Symbolic link (not followed) | `-L` |
| `is-executable` | Existing executable file | `-x` |
| `is-readable` | Existing and readable | `-r` |
| `is-writable` | Existing and writable | `-w` |
| `is-empty` | Empty string | `-z` |
| `is-not-empty` | Non-empty string | `-n` |
| (non-empty file) | Regular file with size > 0 | `-s` |

### `if`, `else if`, and `else` (strict)

Only `if`, `else if`, and `else` are valid; `elif` and `elseif` are
rejected with a parse error suggesting `else if`:

```vsh
var mode = "fast"
if $mode == "safe" {
  echo safe
} else if $mode == "fast" {
  echo fast
} else {
  echo other
}
```

### `for`

`for NAME in SOURCE { ... }` and `for INDEX , NAME in SOURCE { ... }`
iterate VaelShell sources: integer ranges (`1..10`, `1..=10`, including
downward ranges), list literals (`["a", "b", "c"]`), `$args`, and
command substitutions `$(...)` (their output lines are the items,
which covers `$(read-file FILE)` and `$(glob PATTERN)`). The loop
variables are mutable locals restored after the loop.

```vsh
for name in ["Ada", "Lin"] {
  echo "$name"
}
for n in 1..=3 { echo "$n" }
for i, arg in $args { echo "$i: $arg" }
for line in $(read-file input.txt) { echo "$line" }
for path in $(glob "src/*.blood") { echo "$path" }
```

### `while`, `break`, and `continue`

`while CONDITION { ... }` reevaluates the condition before each
iteration. `break` exits the nearest loop (or switch); `continue`
advances the nearest loop. Every loop-body entry consumes the runner's
shared loop budget.

```vsh
var i = 0
while $i < 5 {
  i = $i + 1
  if $i == 2 { continue }
  if $i == 4 { break }
  echo "$i"
}
```

`Runner.max_loop_iterations(n)` sets the total body-entry budget for
one execution (default 100,000). Exceeding it fails with
`ScriptError.LoopLimitExceeded`; this also bounds loops across nested
constructs and command substitutions.

### `switch`, `case`, and `default`

The subject can be bare or parenthesized. Labels are expressions
(strings or words), matched exactly; comma-separated labels are
accepted. Arms use either `case label:` followed by statements, or
`case label { ... }`. `default:` and `default { ... }` are both
supported, must appear at most once, and no `case` arm may follow it. A
matching arm stops unless it executes `fallthrough` or `break`.
`fallthrough` is only allowed as the last statement of an arm that is
not the last arm; it proceeds to the next arm (including `default`)
regardless of the arm's status, which is preserved until the next arm
produces its own.

```vsh
switch (kind) {
case source, script:
  echo code
  break
case text { echo document }
default { echo other }
}
```

### `try`, `catch`, `return`, and `exit`

`try { ... } catch (err) { ... }` binds any failure inside the body—the
first non-zero command status, or a runtime failure—with `$err.code`
(the exit code as a string) and `$err.message`. `catch err { ... }`
and bare `catch { ... }` are also accepted (bare `catch` still binds
`$err`). The body stops at its first failure.

```vsh
try {
  false
} catch (err) {
  echo "failed ($err.code): $err.message"
}
```

`return [code]` and `exit [code]` stop the current script scope with
the given expanded integer code; with no argument they use the last
status. Non-numeric code text is a `ScriptError.RuntimeError`, not a
silent code 1. `exit` ends the script, while `return` ends its current
group/scope.

```vsh
echo before
exit 7
echo not-run
```

## Lists, logical operators, pipelines, and substitution

`&&` runs its right pipeline only after status zero; `||` runs it only
after non-zero. They short-circuit and can chain (`a && b || c`). A
leading `!` negates a pipeline status. Statements are separated by
newline or `;`.

```vsh
false && echo not-run || echo recovered
! false && echo negation-works
```

`a | b | c` passes each stage's captured stdout as the next stage's
stdin. Stages execute in order, not concurrently, and the pipeline
status is the last stage's status. Each stage receives an isolated
environment/cwd/positional state: changes such as `export X = inner` do
not leak to the enclosing script. Output from the final stage is
returned to the outer capture; stage stderr is retained.

`$(script)` parses and runs a nested script in an isolated scope,
inserting its stdout with trailing newline(s) removed (unless the
content is an arithmetic expression, above). Its stderr remains on the
active stderr route. It is not an external shell substitution.

```vsh
var VALUE = $(echo result)
echo "captured: $VALUE"
echo hello | cat | cat
```

Commands also accept the call form `name(arg, ...)` (no space before
`(`), identical to the command form—this is how predicate and builtin
calls such as `is-file($p)` and `read-file($f)` are written.

## Redirection and here-documents

Supported redirects are `>` (truncate stdout), `>>` (append stdout),
`<` (read stdin from file), `2>` and `2>>` (stderr truncate/append),
`&>` and `&>>` (both streams truncate/append), `2>&1` (send stderr to
current stdout destination), and `1>&2` (send stdout to current stderr
destination). Redirections apply in source order. `/dev/null` is
treated portably as a discard/empty input target.

`<<< WORD` supplies the expanded word and a newline as stdin. `<<EOF`
collects lines through an exact delimiter line and expands `$`
references in the body—variables and `$(...)` substitutions alike. A
quoted delimiter (`<<'EOF'` or `<<"EOF"`, including mixed forms like
`<<E'O'F`) disables body expansion. `<<-EOF` strips leading tabs from
each body line and from the closing delimiter line. Here-documents are
collected after the command line's newline; their terminating
delimiter must occupy a line by itself (after tab stripping for
`<<-`).

```vsh
echo message > output.txt
echo more >> output.txt
cat < output.txt
unknown-command 2> errors.txt
echo both &> combined.txt
cat <<< "one line"
cat <<EOF | cat
platform=$host.OS
EOF
cat <<'RAW'
$HOME stays literal
RAW
cat <<-EOF
	body with a leading tab
	EOF
```

## Builtins

Builtins always resolve before external programs and fallback
utilities. Both command form (`name arg ...`) and call form
(`name(arg, ...)`) work for builtins.

| Builtin | Supported form and behavior |
| --- | --- |
| `cd` | `cd [DIR|-]`; no operand uses `HOME`, `-` returns to the previous directory and prints it. Updates `PWD`. |
| `pwd`, `cwd` | Print the runner's current directory (`.` when unset). |
| `pushd` | `pushd DIR`; pushes the current directory onto a stack, changes directory, and prints the new path. |
| `popd` | Pops the directory stack and returns to it; prints it. Fails with status 1 when the stack is empty. |
| `export` | Statement: `export NAME = expr` / `export NAME := expr` (sets the process environment). Command form `export NAME[=VALUE] ...` is also accepted; `-n` unsets. |
| `unset` | `unset NAME ...`; removes environment variables. |
| `true`, `false` | Return status 0 and 1 respectively. |
| `dotenv` | `dotenv [FILE ...]`; loads valid entries from the workspace dotenv format, default `.env`. Missing, oversized, or syntactically invalid files (and invalid/reserved entries) report an error/status 1 without echoing file contents. |
| `print`, `println` | Write space-joined arguments to stdout; `print` adds no newline, `println` appends `\n`. |
| `eprint`, `eprintln` | Same to stderr (no newline / with `\n`). |
| `path-exists` / `exists`, `is-file`, `is-dir`, `is-symlink`, `is-executable`, `is-readable`, `is-writable`, `is-empty`, `is-not-empty` | Predicates (see the table above); exit 0 when true, 1 otherwise. Short aliases `-e -f -d -L -x -r -w -z -n -s` work as conditions and standalone. |
| `read-file` | `read-file FILE`: prints the bounded file contents (raw bytes) to stdout; status 1 when unreadable. |
| `glob` | `glob PATTERN`: prints matching paths (relative to the script cwd, one per line, sorted); no matches still succeeds. |

## Portable fallback utilities

Fallbacks are used only after external lookup fails and only for the
utility names listed here. Their implementations are deliberately
limited; they are not promises of full GNU/BSD option compatibility.

| Utility | Supported options / behavior | Example |
| --- | --- | --- |
| `echo` | Combined `-n`, `-e`, `-E` flags before operands; escapes are interpreted only with `-e` (`\n`, `\t`, `\r`, `\\`, `\a`, `\b`, `\f`, `\v`, `\e`, `\0`, `\xHH`). Default adds newline. | `echo -ne 'a\nb'` |
| `printf` | `printf FORMAT [ARG ...]`; supports `%%`, `%s`, `%b`, `%c`, `%d`/`%i`, `%u`, `%x`/`%X`, `%o`, `%f`/`%F`, `%e`/`%E`, `%g`/`%G`, flags `-+ #0`, width and precision (including `*` taken from an argument), and format reuse while values remain. Width/precision are capped at 65,536; format escapes are interpreted in a single pass; invalid numeric operands format as 0 with exit status 1. `#` adds `0x`/`0X` for non-zero hex and a leading `0` for octal. | `printf '%04d %s\n' 7 item` |
| `cat` | `[-n|-b] [-s] [-E] [--] [FILE ...]`; accepts combined `-n`, `-b`, `-s`, `-E` only (unknown options fail). Without formatting flags it emits operand bytes verbatim, binary-safe. `-E` marks lines that end in a newline with `$`. Reads stdin with no file or for `-`, consuming it at most once. | `cat -n input.txt` |
| `which` | `[-a] [-s] [--] NAME ...`; searches script `PATH`; `-a` prints all matches, `-s` suppresses output (and the not-found diagnostic). Unknown options fail with status 1. | `which -a tool` |
| `mkdir` | `[-p] [--] DIR ...`; `-p` creates parent directories. Unknown options fail with status 1. | `mkdir -p build/out` |
| `rm` | `[-r] [-f] [--] PATH ...`; `-R` aliases `-r`; refuses filesystem roots (`/` and `C:/`), and operands whose final component is `.` or `..` (checked before normalization, so `sub/.` is refused too); `rm -f` with no operands succeeds; without `-r`, directories fail. Symlinks are removed as entries, not followed, and operating through a symlink parent is refused. Unknown options fail with status 1. | `rm -rf build` |
| `cp` | `[-r] [--] SRC ... DEST`; `-R` aliases `-r`; directories require recursive mode; multiple sources require a directory destination; copying a tree into itself or overwriting/operating through a symlink destination is refused. Recursive copy supports regular files/directories and rejects symlinks. Unknown options fail with status 1. | `cp -r assets backup` |
| `mv` | `[-f] [--] SRC ... DEST`; multiple sources require a directory destination; a directory destination is never removed, even with `-f` (only a regular file or symlink may be unlinked before a forced retry). Dangling-symlink sources move fine; operating through a symlink parent is refused. Unknown options fail with status 1. | `mv -f old new` |
| `touch` | `[--] FILE ...`; creates empty missing files; existing regular files are left unchanged (timestamps are not updated); trailing separators and symlink parents are refused; unknown options fail. | `touch build/ready` |
| `sleep` | One non-negative numeric operand in seconds, `s`, or `ms` (`ms` requires an unsigned integer; `inf`/overflow are rejected); validates only and does not suspend in the fallback implementation. | `sleep 250ms` |
| `ls` | `[-a] [-A] [-l] [-1] [-R] [-d] [--] [OPERAND ...]` (default `.`); entries are sorted, one per line. `-a`/`-A` include dotfiles (no synthetic `.`/`..`); `-l` prints kind, permissions, size, and name (` -> target` for symlinks); `-d` lists operands themselves; `-R` recurses with `path:` headers. Unreadable operands set status 1 while other operands are still listed. | `ls -l build` |
| `stat` | `[--] FILE ...`; prints `  File:`, `  Type:`, and (for regular files) `  Size:` lines from metadata (no contents are read). Missing operands set status 1 while later operands are still reported. | `stat build/out.txt` |
| `head` | `[-n N \| -nN \| -N \| -c N \| -cN] [FILE ...]` (default 10 lines); `-n -N`/`-c -N` drop the last N lines/bytes. Multiple inputs get `==> FILE <==` headers. Reads stdin with no files or for `-`. | `head -c 200 access.log` |
| `tail` | `[-n N \| -c N] [-N] [FILE ...]` (default 10 lines); `+N` (`-n +N`/`-c +N`) starts at line/byte N. Headers and stdin handling mirror `head`. | `tail -n +5 access.log` |
| `wc` | `[-l] [-w] [-c] [-m] [--] [FILE ...]`; no flags prints lines, words, bytes (lines count newline bytes); flags print only the selected counts (`-m` counts characters). A single input prints just the counts; multiple files also print a `total` line. | `wc -l access.log` |
| `grep` | `[-i] [-v] [-n] [-c] [-l] [-q] [-E \| -F] [-r] [-e PATTERN] [--] PATTERN [FILE ...]`; the default/`-F` pattern is a literal substring, `-E` is an extended regex (classes, `.`, quantifiers, anchors, alternation, groups). `-r` recurses into directory operands. Status 0 = selected line, 1 = none, 2 = error. | `grep -in error access.log` |
| `basename` | `[-a] [-s SUFFIX] [--] PATH ...` (also the `PATH [SUFFIX]` form); `-a` processes every operand, `-s` strips the suffix when the basename is longer than it. | `basename -s .txt docs/a.txt` |
| `dirname` | `[--] PATH ...`; prints the parent directory of each operand (`.` when there is none). | `dirname build/out/app` |
| `tee` | `[-a] [--append] [--] [FILE ...]`; copies stdin to stdout and to each file (truncating, or appending with `-a`); `-` is stdout only. Operating through a symlink parent is refused. | `generate-report \| tee report.txt` |
| `env` | `[-i] [-u NAME] [NAME=VALUE ...] [COMMAND [ARG ...]]`; with no command prints the (modified) environment as sorted `KEY=VALUE` lines, otherwise runs `COMMAND` (external or fallback) with the modified environment. Missing/denied commands use status 127/126; invalid options 125. | `env -i PATH=/bin greeting=hi printenv` |
| `sort` | `[-r] [-n] [-u] [-f] [-k FIELD] [FILE ...]` (combined flags allowed, e.g. `-nru`); `-k` selects a whitespace-separated field. Status 2 on invalid options or unreadable inputs. | `sort -k 2 -n scores.txt` |
| `join` | `[-t DELIM] [-1 FIELD] [-2 FIELD] [-i] [--] FILE1 FILE2` (exactly two files; `-` reads stdin); prints the join key, then the remaining fields of each file, joined by `DELIM` (space by default). | `join -t , ids.csv names.csv` |
| `tr` | `[-c] [-d] [-s] SET1 [SET2]`; translates, deletes (`-d`), squeezes repeats (`-s`), and complements SET1 (`-c`). Sets support ranges (`a-z`), escapes (`\n`, `\t`, `\0NNN`, …), and `[:class:]` classes. Input is stdin. | `printf '%s' "$name" \| tr a-z A-Z` |
| `rmdir` | `[-p] [--ignore-fail-on-non-empty] [--] DIR ...`; `-p` also removes parent directories that become empty. Non-empty or non-directory operands set status 1; roots and `.`/`..` operands are refused like `rm`. | `rmdir -p build/out` |
| `ln` | `[-s] [-f] [--] TARGET [LINK]`; creates a hard link, or a symbolic link with `-s` (the link defaults to `basename(TARGET)`; a directory link operand means create inside it). `-f` replaces an existing file/symlink. | `ln -sf ../shared/lib.txt lib.txt` |
| `nohup` | `[--] COMMAND [ARG ...]`; runs the command (external or fallback) with its combined stdout/stderr appended to `nohup.out` in the script cwd (nothing is written to the script's own stdout), returning the command's status. Missing operand uses status 125. | `nohup serve --port 8080` |

## Limits and errors

`Runner.new()` defaults to a 100,000 total loop-body-entry budget,
unlimited captured output, and a 300,000 ms (5 minute,
`DEFAULT_TIMEOUT_MS`) script-wide monotonic deadline: the budget runs
from the start of `output`/`run`, is checked between statements, loop
iterations, and pipeline stages, and each external command receives at
most the remaining time. Set limits with
`.max_loop_iterations(n)`, `.max_output_bytes(n)`, and
`.timeout_ms(ms)`; zero output cap and zero timeout mean
unlimited/no bound. Output caps apply independently to captured stdout
and stderr and are enforced at append time in every capture buffer, so
loops and external commands (which get the same bound via
`Command.max_output_bytes`) cannot buffer unbounded output before
truncation; buffers later routed to files or pipeline stages are
therefore capped too. `stdout_truncated` and `stderr_truncated`
report discarded bytes. External commands are the exception on
overflow: a child whose captured stdout or stderr exceeds the cap
fails with a capture-limit `ExecError` (surfaced as
`ScriptError.Exec`) rather than being silently truncated, so the
`*_truncated` flags describe only the runner's own capture buffers
(builtins, fallbacks, and pipeline stages). Lexing enforces the 1 MiB
source and 65,536-token caps during the scan; parsing caps nesting
depth at 64 and the AST at 100,000 nodes; arithmetic nesting is
likewise capped at 64; `rm`/`cp`/`glob` traversals examine at most
100,000 entries, glob patterns at most 4,096 bytes, and `ls -R`/`grep -r`
directory walks additionally cap recursion depth at 64.

`Runner.output()` returns non-zero command status in
`ScriptOutput.code`; `Runner.run()` fails instead. There is no
`set -e` fail-fast mode: use `try { ... } catch (err) { ... }` to
handle failures, and `&&`/`||` chaining for inline recovery. A `catch`
does not swallow loop-limit, timeout, or other fatal failures.

The public `ScriptError` variants are:

| Variant | Typical cause |
| --- | --- |
| `LexError { message, line, column }` | Unterminated quote/substitution/heredoc/block comment, oversized source, or unsupported bare `&`. |
| `ParseError { message, line, column }` | Malformed grammar, `elif`/`elseif`, or `break`/`continue`/`fallthrough` outside a valid construct. Parser positions are currently zero. |
| `ArithmeticError { message }` | Invalid arithmetic, overflow, invalid shift, or division/remainder by zero. |
| `LoopLimitExceeded` | Shared loop-body budget exhausted. |
| `Timeout` | An external command exceeded the configured timeout. |
| `RuntimeError { message }` | Expansion error, immutable/undeclared/reserved assignment, invalid range, immutable redeclaration, or `run()` receiving a non-zero script status. |
| `IoError { message }` | A script redirection could not read/write its file. |
| `Exec(neotales.exec.ExecError)` | Other external process launch/exec failures. |

The lexer limits source to 1 MiB and 65,536 tokens. Expansion nesting
is bounded (including command substitution); an excessive nesting
depth is a `RuntimeError`.

## Deliberate omissions

This subset intentionally has no user-defined functions, `eval`,
general subshells, or REPL. Parenthesized groups `( ... )` are a
parser-supported execution scope, not an OS subshell; their state is
isolated. Process substitution and background jobs are also
unsupported. Use the Blood host API for composition that needs those
facilities rather than assuming a system shell is present.
