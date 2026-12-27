# neotales.linux.mounts reference

The package inspects the Linux mount table. `Mounts.Live` reads `/proc/self/mountinfo` through `std.sys.Fs`; everything else is pure Blood parsing and lookup, so it compiles and tests cleanly on Linux, macOS, and Windows.

## Interface

- Service `Mounts` with layers `Mounts.Live` (needs `std.sys.Fs`) and `Mounts.Memory(move entries)`, plus free helpers `list_mounts`, `find_mount`, `is_mounted`, `find_by_fstype`, `find_by_source`, and `is_available`.
- Parsers: `parse_mountinfo(content)`, `parse_proc_mounts(content)`, and `parse_fstab(content)`, plus `unescape_octal(s)` for kernel octal escapes.
- `MountEntry` fields: `mount_id`, `parent_id`, `major`, `minor`, `root`, `mount_point`, `mount_options`, `optional_fields`, `fs_type`, `source`, and `super_options`. `FstabEntry` fields: `source`, `mount_point`, `fs_type`, `options`, `dump`, and `pass`.

## Platform access

Pure Blood: all three parsers, octal unescaping, path normalization, and the `*_in` lookup helpers. OS call: only `Mounts.Live` reading `/proc/self/mountinfo` via `std.sys.Fs`. There is no FFI and no mount or unmount operation.

## Supported vs not yet supported

| Capability | Status |
| --- | --- |
| Parse `/proc/self/mountinfo`, `/proc/mounts`, and `/etc/fstab` | Supported (pure Blood, every platform) |
| Read the live mount table on Linux | Supported via `Mounts.Live` |
| Resolve a path to its covering mount, exact mount-point checks, filter by type or source | Supported |
| Read the live mount table on macOS and Windows | Not supported; `Mounts.Live` fails with `MountError.Unsupported` |
| Mounting or unmounting filesystems | Not supported |

## Types and errors

- `MountError` variants: `Unsupported`, `Io`, and `Parse`. `MountError.describe(err)` returns a short message.
- Caps: `MAX_MOUNTINFO_BYTES` (8 MiB), `MAX_MOUNT_ENTRIES` (16384), `MAX_OPTIONAL_FIELDS` (128), and `MAX_MOUNT_OPTIONS` (256). Exceeding a cap, a malformed line, a missing `-` separator, a bad numeric or device field, a literal or decoded NUL, or invalid UTF-8 in live mountinfo text fails with `Parse`.

`find_mount` on an empty or NUL-bearing path returns `None` through `find_mount_in` and fails with `Parse` at the service layer. `is_mounted` never fails for those paths; it returns `false`.
