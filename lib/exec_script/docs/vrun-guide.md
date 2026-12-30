# `.vrun` language guide

`.vrun` is a compact command-script language interpreted by Blood's
`exec_script` package. It gives scripts a stable, portable core without
requiring a POSIX shell. The examples below are script text; run them through
`Runner.output(source)` or `Runner.run(source)` as shown in the package
[README](../README.md).

## Model and portability

Commands resolve in this order:

1. Language builtins (such as `cd`, `export`, and `test`).
2. An external executable found on the script's effective `PATH` (or an
   explicit relative/absolute path). It is launched directly, with the
   script's cwd/environment and optional timeout—not through a shell.
3. An in-process portable fallback for `echo`, `print`, `printf`, `cat`,
   `which`, `mkdir`, `rm`, `cp`, `mv`, `touch`, or `sleep`.
4. Otherwise, status 127 and a `command not found` diagnostic.

Therefore, an external `cat` found on `PATH` runs instead of the fallback;
clearing the environment can remove `PATH` and cause the fallback to be used.
This helps on Windows and minimal containers but does not make arbitrary
external commands portable. Builtin names always take precedence.

## Lexing, quoting, and separators

Whitespace separates words. `;` and a newline separate statements. A `#`
begins a comment at a token boundary and runs to the end of the line:

```sh
# A comment
echo first; echo second
echo third # trailing comment
```

Single quotes preserve their contents literally. Double quotes preserve a
single argument while still expanding variables, arithmetic, and command
substitutions. Within double quotes, `\"`, `\\`, and `\$` escape those
characters; `\n`, `\t`, and `\r` produce corresponding characters. A
backslash immediately followed by a newline joins physical lines:

```sh
NAME='a $ stays literal'
echo "$NAME"
echo "quote: \" and slash: \\"
echo one \
     two
```

The last command receives `one` and `two` as separate words. A backslash
newline inside double quotes is removed as well.

## Variables and expansion

An assignment at the start of a command word list sets a persistent script
variable. A standalone assignment has status zero. `export NAME=value` also
sets a variable; `unset NAME` removes it. `NAME=value command` applies the
binding only while that command runs. Values are strings.

```sh
COLOR=blue
export GREETING="hello"
echo "$GREETING $COLOR"
TEMP=local echo "$TEMP"
unset COLOR
```

Basic forms are `$NAME` and `${NAME}`. Unset variables expand to an empty
string. Braced parameter operators distinguish unset from empty:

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

Operands can themselves contain expansions. For example:

```sh
unset NAME
echo "${NAME:-guest}"
EMPTY=
echo "${EMPTY-default}|${EMPTY:-default}"
echo "${NAME:=assigned}"
echo "$NAME"
```

Positional arguments are supplied by the host runner using `.arg()` or
`.args()`. `$1` through `$9` select arguments, `$#` is their count, and
standalone `"$@"` expands to one argument per positional value (including
empty values and spaces). Embedded `$@` joins values with spaces. `$0` is the
literal `vrun`. `shift [N]` drops N leading arguments (default 1); shifting
past the available arguments fails with status 1.

`$?` and `$EXIT_CODE` both expand to the most recent completed status
(the spelling `$EXITCODE` without the underscore is not a variable).
`$*` joins positional values with spaces. These are read-only runtime facts:
`$VAEL_OS` (`linux`, `macos`, `windows`, or `wasm`), `$VAEL_ARCH`
(`x86_64` or `aarch64`), `$VAEL_OS_FAMILY` (`unix` or `windows`),
`$VAEL_EXE_SUFFIX` (empty except `.exe` on Windows), and `$VAEL_PATH_SEP`
(`/` or `\`). Assigning or unsetting these runtime names is a
`ScriptError.RuntimeError`.

## Checked integer arithmetic

`$(( expression ))` evaluates signed 64-bit decimal integer arithmetic and
expands to the decimal result. Variables may be referenced as `$NAME`,
`${NAME}`, or bare names; a missing name reads as zero and a set non-numeric
value is an error. Operators, from lower to higher precedence, are:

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

Division truncates toward zero. Arithmetic overflow, invalid shift amounts
(outside 0–63), and division or remainder by zero produce
`ScriptError.ArithmeticError`; no wrapping is performed.

```sh
count=5
echo $(( (count + 3) * 2 ))
echo $(( 10 / 3 )) $(( 10 % 3 ))
echo $(( 1 << 4 )) $(( 255 & 15 ))
echo $(( 2 < 3 && 4 != 0 ))
```

## Conditions and control flow

Blocks use braces. Conditions can be `true`/`false`, `!`, parenthesized
conditions, `&&`/`||`, a supported unary test, a word comparison, or a
pipeline whose status is zero. Word comparisons support `==`, `!=`, `<`,
`<=`, `>`, and `>=`; numeric integer/decimal operands compare numerically,
otherwise operands compare lexicographically by UTF-8 bytes.

Unary condition tests are `-e` (exists), `-f` (regular file), `-d`
(directory), `-s` (non-empty file), `-z` (empty string), `-n` (non-empty
string), `-x` (executable file), and `-L` (symlink).

### `if`, `elseif`, and `else`

The exact keyword is `elseif` (also accepted: `elif` and `else if`).

```sh
mode=fast
if $mode == safe {
  echo safe
} elseif $mode == fast {
  echo fast
} else {
  echo other
}
```

### `for`

`for NAME in ... { ... }` accepts a whitespace-separated word list,
half-open `start..end` and inclusive `start..=end` integer ranges (ranges
also count downward), standalone `"$@"`, and these special sources:
`lines < FILE`, `lines $(command)`, and `glob PATTERN`. `glob` supports `*`
and `?` per path component, omits dot-prefixed entries, and does not support
recursive `**`. A loop variable is restored (or removed if previously
unset) after the loop.

```sh
for name in Ada Lin {
  echo "$name"
}
for n in 1..=3 { echo "$n" }
for arg in "$@" { echo "arg=[$arg]" }
for line in lines < input.txt { echo "$line" }
for line in lines $(cat input.txt) { echo "$line" }
for path in glob "src/*.blood" { echo "$path" }
```

### `while`, `break`, and `continue`

`while CONDITION { ... }` reevaluates the condition before each iteration.
`break` exits the nearest loop (or switch); `continue` advances the nearest
loop. Every loop-body entry consumes the runner's shared loop budget.

```sh
i=0
while $i < 5 {
  i=$(($i + 1))
  if $i == 2 { continue }
  if $i == 4 { break }
  echo "$i"
}
```

`Runner.max_loop_iterations(n)` sets the total body-entry budget for one
execution (default 100,000). Exceeding it fails with
`ScriptError.LoopLimitExceeded`; this also bounds loops across nested
constructs and command substitutions.

### `switch`, `case`, and `default`

The subject can be bare or parenthesized. Labels are exact string matches;
comma-separated labels are accepted. Arms use either `case label:`
followed by statements, or `case label { ... }`. `default:` and
`default { ... }` are both supported, must appear at most once, and no
`case` arm may follow it. A matching arm stops unless it executes
`fallthrough` or `break`. `fallthrough` is only allowed as the last
statement of an arm that is not the last arm; it proceeds to the next arm
(including `default`) regardless of the arm's status, which is preserved
until the next arm produces its own.

```sh
switch (kind) {
case source, script:
  echo code
  break
case text { echo document }
default { echo other }
}
```

### `try`, `catch`, `return`, and `exit`

`try` catches non-zero command-list statuses, not parser/runtime errors.
`catch N` matches one or more integer statuses (comma-separated); a bare
`catch` matches any status and must be the last arm. The catch body runs as
ordinary script code.

```sh
try {
  false
} catch 2, 3 {
  echo status-two-or-three
} catch {
  echo any-other-failure
}
```

`return [code]` and `exit [code]` stop the current script scope with the
given expanded integer code; with no argument they use the last status.
Non-numeric code text is a `ScriptError.RuntimeError`, not a silent
code 1. `exit` ends the script, while `return`
ends its current group/scope.

```sh
echo before
exit 7
echo not-run
```

`return` is useful when a script is being used as a scoped script body:

```sh
echo before
return 4
echo not-run
```

## Lists, logical operators, pipelines, and substitution

`&&` runs its right pipeline only after status zero; `||` runs it only after
non-zero. They short-circuit and can chain (`a && b || c`). A leading `!`
negates a pipeline status. Statements are separated by newline or `;`.

```sh
false && echo not-run || echo recovered
! false && echo negation-works
```

`a | b | c` passes each stage's captured stdout as the next stage's stdin.
Stages execute in order, not concurrently, and the pipeline status is the
last stage's status. Each stage receives an isolated environment/cwd/
positional state: changes such as `export X=inner` do not leak to the
enclosing script. Output from the final stage is returned to the outer
capture; stage stderr is retained.

`$(script)` parses and runs a nested script in an isolated scope, inserting
its stdout with trailing newline(s) removed. Its stderr remains on the
active stderr route. It is not an external shell substitution.

```sh
VALUE=$(echo result)
echo "captured: $VALUE"
echo hello | cat | cat
```

## Redirection and here-documents

Supported redirects are `>` (truncate stdout), `>>` (append stdout), `<`
(read stdin from file), `2>` and `2>>` (stderr truncate/append), `&>` and
`&>>` (both streams truncate/append), `2>&1` (send stderr to current stdout
destination), and `1>&2` (send stdout to current stderr destination).
Redirections apply in source order. `/dev/null` is treated portably as a
discard/empty input target.

`<<< WORD` supplies the expanded word and a newline as stdin. `<<EOF`
collects lines through an exact delimiter line and expands `$` references in
the body — variables, `$((...))` arithmetic, and `$(...)` command
substitutions alike. A quoted delimiter (`<<'EOF'` or `<<"EOF"`, including
mixed forms like `<<E'O'F`) disables body
expansion. Here-documents are collected after the command line's newline;
their terminating delimiter must occupy a line by itself.

```sh
echo message > output.txt
echo more >> output.txt
cat < output.txt
unknown-command 2> errors.txt
echo both &> combined.txt
cat <<< "one line"
cat <<EOF | cat
platform=$VAEL_OS
EOF
cat <<'RAW'
$HOME stays literal
RAW
```

## Builtins

Builtins always resolve before external programs and fallback utilities.

| Builtin | Supported form and behavior |
| --- | --- |
| `cd` | `cd [DIR|-]`; no operand uses `HOME`, `-` returns to the previous directory and prints it. Updates `PWD`. |
| `pwd`, `cwd` | Print the runner's current directory (`.` when unset). |
| `pushd` | `pushd DIR`; pushes the current directory onto a stack, changes directory, and prints the new path. |
| `popd` | Pops the directory stack and returns to it; prints it. Fails with status 1 when the stack is empty. |
| `export` | `export NAME[=VALUE] ...`; `-n` unsets subsequent names; `-p` is accepted and ignored; unknown options fail with status 1. |
| `unset` | `unset NAME ...`; `--` ends option processing; unknown options and invalid names fail with status 1. |
| `true`, `false`, `:` | Return status 0, 1, and 0 respectively. |
| `set` | `set -e` enables fail-fast; `set +e` disables it. Unknown option letters fail with status 1. `--` ends option processing. |
| `shift` | `shift [N]`, default 1; invalid/excess count returns status 1. |
| `dotenv` | `dotenv [FILE ...]`; loads valid entries from the workspace dotenv format, default `.env`. Missing, oversized, or syntactically invalid files (and invalid/read-only entries) report an error/status 1 without echoing file contents. Runtime facts cannot be overwritten. |
| `test`, `[` | `test EXPR` / `[ EXPR ]` (closing `]` required). See tests below. |

The `test` builtin supports a single non-empty string, unary `!`, `-e`,
`-f`, `-d`, `-s`, `-z`, `-n`, `-x`, `-L`, string comparisons (`=`, `==`,
`!=`, `<`, `>`, `<=`, `>=`), numeric comparisons (`-eq`, `-ne`, `-lt`,
`-le`, `-gt`, `-ge`), and `-a`/`-o` conjunction/disjunction.

```sh
if -f input.txt && -n "$MODE" {
  echo ready
}
```

Blocks are brace-delimited; `then`/`fi` are not syntax. The `test` and `[`
builtins are standalone commands, and can be used in command lists such as
`test -f input.txt && echo ready`.

## Portable fallback utilities

Fallbacks are used only after external lookup fails and only for the utility
names listed here. Their implementations are deliberately limited; they are
not promises of full GNU/BSD option compatibility.

| Utility | Supported options / behavior | Example |
| --- | --- | --- |
| `echo` | Combined `-n`, `-e`, `-E` flags before operands; escapes are interpreted only with `-e` (`\n`, `\t`, `\r`, `\\`, `\a`, `\b`, `\f`, `\v`, `\e`, `\0`, `\xHH`). Default adds newline. | `echo -ne 'a\nb'` |
| `print` | Combined `-n`, `-r`, and `--`; interprets escapes unless `-r`; default adds newline. | `print -r 'raw\ntext'` |
| `printf` | `printf FORMAT [ARG ...]`; supports `%%`, `%s`, `%b`, `%c`, `%d`/`%i`, `%u`, `%x`/`%X`, `%o`, `%f`/`%F`, `%e`/`%E`, `%g`/`%G`, flags `-+ #0`, width and precision (including `*` taken from an argument), and format reuse while values remain. Width/precision are capped at 65,536; format escapes are interpreted in a single pass; invalid numeric operands format as 0 with exit status 1. `#` adds `0x`/`0X` for non-zero hex and a leading `0` for octal. | `printf '%04d %s\n' 7 item` |
| `cat` | `[-n|-b] [-s] [-E] [--] [FILE ...]`; accepts combined `-n`, `-b`, `-s`, `-E` only (unknown options fail). Without formatting flags it emits operand bytes verbatim, binary-safe. `-E` marks lines that end in a newline with `$`. Reads stdin with no file or for `-`, consuming it at most once. | `cat -n input.txt` |
| `which` | `[-a] [-s] [--] NAME ...`; searches script `PATH`; `-a` prints all matches, `-s` suppresses output (and the not-found diagnostic). Unknown options fail with status 1. | `which -a tool` |
| `mkdir` | `[-p] [--] DIR ...`; `-p` creates parent directories. Unknown options fail with status 1. | `mkdir -p build/out` |
| `rm` | `[-r] [-f] [--] PATH ...`; `-R` aliases `-r`; refuses filesystem roots (`/` and `C:/`), and operands whose final component is `.` or `..` (checked before normalization, so `sub/.` is refused too); `rm -f` with no operands succeeds; without `-r`, directories fail. Symlinks are removed as entries, not followed, and operating through a symlink parent is refused. Unknown options fail with status 1. | `rm -rf build` |
| `cp` | `[-r] [--] SRC ... DEST`; `-R` aliases `-r`; directories require recursive mode; multiple sources require a directory destination; copying a tree into itself or overwriting/operating through a symlink destination is refused. Recursive copy supports regular files/directories and rejects symlinks. Unknown options fail with status 1. | `cp -r assets backup` |
| `mv` | `[-f] [--] SRC ... DEST`; multiple sources require a directory destination; a directory destination is never removed, even with `-f` (only a regular file or symlink may be unlinked before a forced retry). Dangling-symlink sources move fine; operating through a symlink parent is refused. Unknown options fail with status 1. | `mv -f old new` |
| `touch` | `[--] FILE ...`; creates empty missing files; existing regular files are left unchanged (timestamps are not updated); trailing separators and symlink parents are refused; unknown options fail. | `touch build/ready` |
| `sleep` | One non-negative numeric operand in seconds, `s`, or `ms` (`ms` requires an unsigned integer; `inf`/overflow are rejected); validates only and does not suspend in the fallback implementation. | `sleep 250ms` |

## Limits and errors

`Runner.new()` defaults to a 100,000 total loop-body-entry budget, unlimited
captured output, and a 300,000 ms (5 minute, `DEFAULT_TIMEOUT_MS`)
script-wide monotonic deadline: the budget runs from the start of
`output`/`run`, is checked between statements, loop iterations, and
pipeline stages, and each external command receives at most the remaining
time. Set limits with
`.max_loop_iterations(n)`, `.max_output_bytes(n)`, and `.timeout_ms(ms)`;
zero output cap and zero timeout mean unlimited/no bound. Output caps apply
independently to captured stdout and stderr and are enforced at append
time in every capture buffer, so loops and external commands (which get
the same bound via `Command.max_output_bytes`) cannot buffer unbounded
output before truncation; buffers later routed to files or pipeline
stages are therefore capped too. `stdout_truncated` and
`stderr_truncated` report discarded bytes. External commands are the
exception on overflow: a child whose captured stdout or stderr exceeds
the cap fails with a capture-limit `ExecError` (surfaced as
`ScriptError.Exec`) rather than being silently truncated, so the
`*_truncated` flags describe only the runner's own capture buffers
(builtins, fallbacks, and pipeline stages). Lexing enforces the 1 MiB source and
65,536-token caps during the scan; parsing caps nesting depth at 64 and the
AST at 100,000 nodes; arithmetic nesting is likewise capped at 64;
`rm`/`cp`/`glob` traversals examine at most 100,000 entries, and glob
patterns at most 4,096 bytes.

`Runner.output()` returns non-zero command status in `ScriptOutput.code`;
`Runner.run()` fails instead. `set -e` can stop execution on an unhandled
non-zero statement, with condition/`&&`/`||` handling suppressing fail-fast
for the tested branch. Catchable statuses in `try` are distinct from thrown
errors: a `catch` does not swallow parser, arithmetic, timeout, I/O, or other
`ScriptError` failures.

The public `ScriptError` variants are:

| Variant | Typical cause |
| --- | --- |
| `LexError { message, line, column }` | Unterminated quote/substitution/heredoc, oversized source, or unsupported bare `&`. |
| `ParseError { message, line, column }` | Malformed grammar or `break`/`continue`/`fallthrough` outside a valid construct. Parser positions are currently zero. |
| `ArithmeticError { message }` | Invalid arithmetic, overflow, invalid shift, or division/remainder by zero. |
| `LoopLimitExceeded` | Shared loop-body budget exhausted. |
| `Timeout` | An external command exceeded the configured timeout. |
| `RuntimeError { message }` | Expansion error, invalid/read-only assignment, invalid range, or `run()` receiving a non-zero script status. |
| `IoError { message }` | A script redirection could not read/write its file. |
| `Exec(neotales.exec.ExecError)` | Other external process launch/exec failures. |

The lexer limits source to 1 MiB and 65,536 tokens. Expansion nesting is
bounded (including command substitution); an excessive nesting depth is a
`RuntimeError`.

## Deliberate omissions

`.vrun` intentionally has no user-defined shell functions, `eval`, general
subshells, or REPL. Parenthesized groups `( ... )` are a parser-supported
execution scope, not an OS subshell; their state is isolated. Process
substitution and background jobs are also unsupported. Use the Blood host
API for composition that needs those facilities rather than assuming a
system shell is present.
