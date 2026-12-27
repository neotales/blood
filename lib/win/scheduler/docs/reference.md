# neotales.win.scheduler reference

The package manages the Windows Task Scheduler in pure Blood. `TaskScheduler.Live` renders Task Scheduler 2.0 XML, stages it in a private temp file, and drives `schtasks.exe` through `neotales.exec` (`Create`, `Query`, `Run`, `End`, `Change`, `Delete`). There is no COM ABI and no C FFI. A missing `schtasks.exe` binary on Windows reports `CommandFailed("schtasks.exe not found")`.

## Interface

- Service `TaskScheduler` with layers `TaskScheduler.Live` (needs `std.sys.Process`, `std.sys.Env`, `std.sys.Fs`) and `TaskScheduler.Memory`, plus methods `is_supported`, `create(spec, force)`, `delete(name)`, `query(name)`, `run(name)`, `stop(name)`, `set_enabled(name, enabled)`, and `list(folder)`. The free `is_supported()` is a pure compile-time check.
- Types: `TaskSpec` (with `new(name, trigger, command)`), `TaskAction`, `Trigger`, `Weekday` (`.Monday` to `.Sunday`, with `xml_name()`), `RunLevel` (`.LeastPrivilege`, `.HighestAvailable`, with `xml_name()`), and `TaskInfo`.
- XML and parsing: `TaskSpec.to_xml(spec)`, `TaskSpec.to_xml_utf16le_bom(spec)`, `to_xml_utf16le_bytes(text)`, `is_task_xml(xml)`, and `parse_query_csv(text)`. Command builders: `create_command`, `create_from_xml_file_command`, `delete_command`, `query_command`, `run_command`, `stop_command`, `enable_command`, `disable_command`, and `list_command`.

## Platform access

Pure Blood: spec validation, Task Scheduler 2.0 XML rendering (including UTF-16LE-with-BOM encoding), name validation, folder filtering, query CSV parsing, and the memory layer. OS calls: `Live` runs bounded `schtasks.exe` commands (30 second timeout) and stages XML under `%LOCALAPPDATA%\neotales-win-scheduler` (falling back to `%TEMP%`, `%TMP%`, `%SystemRoot%\Temp`, then `C:\Windows\Temp`) in a fresh `0700` directory holding a `0600` file, removed on every exit.

## Supported vs not yet supported

| Capability | Status |
| --- | --- |
| Task create, query, run, stop, enable, disable, list, delete on Windows | Supported via `TaskScheduler.Live` |
| Daily, weekly, interval, once, on-logon, and on-boot triggers | Supported |
| Deterministic tests on Linux and macOS | Supported via `TaskScheduler.Memory` |
| Scheduler access off Windows | Not supported; fails with `SchedulerError.UnsupportedPlatform` |
| Non-English `schtasks` output classification | Limited; failures collapse to `CommandFailed` because classification matches English text only |

## Types and errors

- `SchedulerError` variants: `UnsupportedPlatform`, `NotFound`, `AlreadyExists`, `AccessDenied`, `InvalidTaskName`, `InvalidSpec`, `CommandFailed(str)`, and `Timeout`. Payloads are short generic reasons; captured output is never echoed into an error. `describe` returns a short message.
- Parity note: `run` of a disabled task fails with `InvalidSpec` on `Memory`, while the native `schtasks /Run` failure is classified `CommandFailed` on `Live`. Only a bounded snippet of output (first 4 KiB of each stream, ASCII-folded) is inspected for classification.

Task names over 260 characters, with a trailing backslash, empty, `.` or `..` segments, `/`, a leading `-`, segment whitespace, `: * ? " < > |`, or control characters fail with `InvalidTaskName`. An empty action command, a malformed trigger datetime, a zero interval, or an interval over 44640 minutes fails with `InvalidSpec`.
