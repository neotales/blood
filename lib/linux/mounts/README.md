# neotales.linux.mounts

Linux mount-table inspection for Blood: parse `/proc/self/mountinfo`,
`/proc/mounts`, and `/etc/fstab` in pure Blood, then list mounts and
resolve paths to the mount covering them. The parsers and lookup helpers
are pure Blood, and the `Mounts` service has a deterministic in-memory
layer, so the package compiles and tests cleanly on Linux, macOS, and
Windows — only the `Live` layer needs Linux at runtime.

| Layer | Behavior |
| --- | --- |
| `Mounts.Live` | Reads `/proc/self/mountinfo` via `std.sys.Fs` on Linux (bounded at 8 MiB); fails with `MountError.Unsupported` on macOS/Windows |
| `Mounts.Memory(entries)` | Fixed in-memory snapshot (lookups run inside the lock and clone only their results); identical semantics on every platform |

## Install

This package lives at `lib/linux/mounts` in the `neotales/blood` workspace
(`package.blood` declares `neotales.linux.mounts` 0.1.0, no dependencies).
Consume it from another Blood project with:

```sh
blood pkg add github:neotales/blood --path lib/linux/mounts
```

Pin a release tag (`@vX.Y.Z`) once one is published.

All symbols live in the `neotales.linux.mounts` namespace. Examples below
are written as a consumer in another namespace would write them.

## Wiring a layer

Operations go through the `Mounts` service. Provide one layer at the root
(typically `main` or a test), alongside `std.sys.Host` for `Live` (it
supplies `std.sys.Fs`):

```blood
// Live kernel mount table. On macOS/Windows every operation fails
// with MountError.Unsupported.
provide { std.sys.Host, neotales.linux.mounts.Mounts.Live } { ... }

// Deterministic snapshot: identical lookup semantics everywhere.
provide { neotales.linux.mounts.Mounts.Memory(move entries) } { ... }
```

## Examples

### 1. List live mounts and find the mount covering a path

`find_mount` returns the entry with the longest matching mount point
(last entry wins for stacked/overmounted paths).

```blood
pub fn root_fs_type() -> str needs { neotales.linux.mounts.Mounts } fails { neotales.linux.mounts.MountError } {
    let mounts = neotales.linux.mounts.Mounts.list_mounts()?
    assert mounts.len() > 0u64
    match neotales.linux.mounts.Mounts.find_mount("/")? {
        .Some(root) => root.fs_type.clone(),
        .None => "",
    }
}
// On a typical Linux host, root_fs_type()? == "ext4" (or "xfs", "btrfs", …).
```

```blood
pub fn covering_fs(path: str) -> str needs { neotales.linux.mounts.Mounts } fails { neotales.linux.mounts.MountError } {
    match neotales.linux.mounts.Mounts.find_mount(path)? {
        .Some(entry) => entry.fs_type.clone(),
        .None => "",
    }
}
// covering_fs("/boot/efi/EFI/BOOT/BOOTX64.EFI")? — the fs type of /boot/efi
// covering_fs("/etc/fstab")? — the fs type of / (the root mount)
```

### 2. Is this path itself a mount point?

`is_mounted` is an exact mount-point check (trailing slashes ignored).
A path merely *covered* by a mount reports `false` — use `find_mount`
for coverage.

```blood
pub fn checked() -> bool needs { neotales.linux.mounts.Mounts } fails { neotales.linux.mounts.MountError } {
    let at_boot = neotales.linux.mounts.Mounts.is_mounted("/boot")?
    let under_boot = neotales.linux.mounts.Mounts.is_mounted("/boot/grub")?
    at_boot && !under_boot
}
```

### 3. Filter by filesystem type or source

```blood
pub fn tmpfs_points() -> Vec<str> needs { neotales.linux.mounts.Mounts } fails { neotales.linux.mounts.MountError } {
    let out: Vec<str> = []
    for entry in neotales.linux.mounts.Mounts.find_by_fstype("tmpfs")? {
        out.push(entry.mount_point.clone())
    }
    out
}

pub fn root_source() -> str needs { neotales.linux.mounts.Mounts } fails { neotales.linux.mounts.MountError } {
    let matches = neotales.linux.mounts.Mounts.find_by_source("/dev/sda1")?
    if matches.len() == 1u64 { matches[0].mount_point.clone() } else { "" }
}
```

### 4. Read-only mounts

`is_read_only()` checks for the exact `ro` token in the mount options or
the superblock options; `has_option(name)` does the same for any option.

```blood
pub fn read_only_points(entries: Vec<neotales.linux.mounts.MountEntry>) -> Vec<str> {
    let out: Vec<str> = []
    for entry in entries {
        if entry.is_read_only() {
            out.push(entry.mount_point.clone())
        }
    }
    out
}
// read_only_points(parsed) includes "/proc" and "/sys" on a typical host.
```

### 5. Parse mountinfo text directly (no service needed)

The parsers are pure Blood and fail with `MountError.Parse` on the first
malformed line. `parse_mountinfo` splits fields on single spaces exactly
as the kernel emits them (never collapsing runs), so an empty source
(double space, `... - tmpfs  rw`) and an empty trailing super-options
field parse as empty, while an empty mount point is malformed; an
embedded `\r` is field content, not a separator (only CRLF line endings
lose their `\r`). It accepts up to `MAX_OPTIONAL_FIELDS` (128) optional
fields before the `-` separator — zero, one (`shared:1`), or several
(`shared:1 master:2 propagate:1`) — and octal-unescapes fields, so a
mount point with a space (`/mnt/with\040space` in the kernel text)
arrives as `"/mnt/with space"`. All parsers reject input over
`MAX_MOUNTINFO_BYTES` (8 MiB), more than `MAX_MOUNT_ENTRIES` (16384)
entries, more than `MAX_MOUNT_OPTIONS` (256) options in one field, or a
literal/octal-decoded (`\000`) NUL byte in any field.

```blood
pub fn parse_sample() -> neotales.linux.mounts.MountEntry fails { neotales.linux.mounts.MountError } {
    let entries = neotales.linux.mounts.parse_mountinfo(
        "36 35 98:0 / / rw,relatime shared:1 master:2 - ext4 /dev/sda1 rw,errors=remount-ro\n"
    )?
    entries[0].clone()
}
// parse_sample()?.mount_options == ["rw", "relatime"]
// parse_sample()?.optional_fields == ["shared:1", "master:2"]
// parse_sample()?.super_options == ["rw", "errors=remount-ro"]
```

### 6. Parse `/proc/mounts` and `/etc/fstab`

`/proc/mounts` has six columns (`source mount_point fs_type options dump
pass`); the single options column lands in `mount_options`, the
id/`major:minor`/optional fields are zeroed, and `root` is `"/"`.
fstab parsing skips `#` comments and blank lines, handles tabs, and
defaults the optional `dump`/`pass` columns to `0`.

```blood
pub fn proc_mounts_sample() -> Vec<neotales.linux.mounts.MountEntry> fails { neotales.linux.mounts.MountError } {
    neotales.linux.mounts.parse_proc_mounts(
        "/dev/sda1 / ext4 rw,relatime 0 1\nproc /proc proc ro,nosuid 0 0\n"
    )?
}
// proc_mounts_sample()?[1].is_read_only() == true

pub fn fstab_sample() -> Vec<neotales.linux.mounts.FstabEntry> fails { neotales.linux.mounts.MountError } {
    neotales.linux.mounts.parse_fstab(
        "# root filesystem\n/dev/sda1 / ext4 errors=remount-ro 0 1\n/dev/sda2 none swap sw\n"
    )?
}
// fstab_sample()?[0].pass == 1u32
// fstab_sample()?[1].dump == 0u32   (absent columns default to 0)
```

### 7. Unescape kernel octal sequences

```blood
pub fn unescape_sample() -> bool {
    // \040 space, \011 tab, \012 newline, \134 backslash, any \NNN.
    neotales.linux.mounts.unescape_octal("a\\040b\\011c\\134d") == "a b\tc\\d"
}
```

A backslash not followed by three octal digits (or by a value above
`\377`) is left literal. Decoding is byte-wise, so escaped multi-byte
UTF-8 reassembles correctly; invalid UTF-8 produced by decoding (say
`\377` on its own) becomes U+FFFD replacement characters.

### 8. Lookups over a pre-parsed list (no service)

`find_mount_in` / `is_mounted_in` / `find_by_fstype_in` /
`find_by_source_in` apply the service's lookup rules to any entry list —
handy in tests and for canned snapshots.

```blood
pub fn lookup_sample() -> str {
    let entries = neotales.linux.mounts.parse_mountinfo(
        "36 35 98:0 / / rw - ext4 /dev/sda1 rw\n40 36 8:2 / /boot rw - vfat /dev/sda2 rw\n"
    ) ?? []
    match neotales.linux.mounts.find_mount_in(entries, "/boot/grub/grub.cfg") {
        .Some(entry) => entry.mount_point.clone(),
        .None => "",
    }
}
// lookup_sample() == "/boot"   ("/bootfoo" would resolve to "/", not "/boot")
```

Note the `?? []`: `parse_mountinfo` fails with `MountError.Parse`, and
`??` supplies the empty list instead. In a `fails { MountError }`
function, prefer `?` so malformed input surfaces as an error.

## Lookup semantics

- **`find_mount(path)`** — longest mount point that equals `path` or is
  a `/`-boundary prefix of it (`/boot` covers `/boot/grub` but not
  `/bootfoo`); `/` covers every absolute path. Both the path and mount
  points are lexically normalized first: trailing slashes are ignored
  (`/boot/` ≡ `/boot`), and repeated slashes, `.`, and `..` components
  are folded (`//boot/efi`, `/boot/./efi`, and `/boot/grub/../efi` all
  resolve like `/boot/efi`; a `..` at the root stays at the root).
  Stacked mounts (same mount point twice): the **last** entry wins.
  Empty paths, NUL-bearing paths (the service `find_mount` fails with
  `MountError.Parse`; the pure helpers return `None`/`false`), and
  relative paths with no absolute match yield `None`.
- **`is_mounted(path)`** — exact mount-point membership after the same
  lexical normalization (`/boot/efi/file` under `/boot` is `false`).
- **`find_by_fstype` / `find_by_source`** — exact matches, in
  mount-table order.
- **`Mounts.Live`** re-reads `/proc/self/mountinfo` on every call
  (bounded at 8 MiB), so recent mounts/unmounts are reflected.
  `find_mount` first canonicalizes the path with `Fs.resolve` when
  that succeeds — expanding symlinks against the real filesystem —
  then verifies the winner's device against `stat`, so a mount hidden
  under a later overmount does not shadow the covering mount (the
  snapshot is retried once on a race); when canonicalization or
  `stat` cannot verify, the lexical result stands. The pure
  `find_mount_in` helper remains lexical only, so it can still name a
  hidden mount under an overmount. Limitation: Blood's `Stat` exposes
  no `STATX_MNT_ID`, so mounts sharing one device (bind mounts, btrfs
  subvolumes) are not disambiguated beyond the device check.

## Errors

Every failure is a `MountError` (`Unsupported`, `Io`, `Parse`).
`Parse` covers malformed lines, invalid UTF-8 in the live mountinfo
text, exceeded caps (`MAX_MOUNTINFO_BYTES`, `MAX_MOUNT_ENTRIES`,
`MAX_OPTIONAL_FIELDS`, `MAX_MOUNT_OPTIONS`), literal or octal-decoded
NUL bytes in parsed fields, and a NUL byte in a service `find_mount`
path; `Io` is reserved for failing to read `/proc/self/mountinfo`.
Absence is reported as `None`/`false`/`[]` by the lookups, never as a
failure. Errors carry no payloads — no file contents, paths, or other
input — so they are safe to log. `describe()` renders a short message:

```blood
// neotales.linux.mounts.MountError.Parse.describe() == "mount table entry is malformed"
```

## Testing

```sh
blood test lib/linux/mounts   # 25 tests, all platforms
blood check
blood lint lib/linux/mounts
```

The suite covers octal unescaping (including literal fallbacks, escapes
inside options, escaped commas, multi-byte UTF-8 reassembly, and invalid
UTF-8 becoming U+FFFD), mountinfo with 0/1/many optional fields, exact
single-space field parsing (empty source/super-options, empty mount
point, embedded CR, CRLF), escaped spaces and backslashes, stacked
mounts, malformed-line `Parse` failures, literal and octal NUL rejection
in every field, the `MAX_*` caps (bytes, entries, optional fields,
options), `/proc/mounts` mapping, fstab comments/blanks/tabs and optional
`dump`/`pass` columns, longest-prefix and boundary matching, lexical
normalization of `//`, `.`, and `..` in the pure lookups, exact
`is_mounted`, read-only / `has_option` helpers, fstype/source filters,
the `st_dev` encoding, and `Mounts.Memory` end-to-end (including
provide-scope isolation and an empty snapshot).
The live test is gated on `std.os.linux()`: on Linux it provides
`std.sys.Host` + `Mounts.Live` and asserts the real mountinfo lists
mounts and resolves `/`; elsewhere it asserts `MountError.Unsupported`.

## API summary

| Symbol | Kind | Notes |
| --- | --- | --- |
| `MountEntry` | struct | mountinfo fields; `is_read_only()`, `has_option(name)` |
| `FstabEntry` | struct | `source`, `mount_point`, `fs_type`, `options`, `dump`, `pass` |
| `MountError` | enum | `Unsupported`, `Io`, `Parse` (malformed input, caps, NULs); `describe()` is input-free |
| `MAX_MOUNTINFO_BYTES` / `MAX_MOUNT_ENTRIES` / `MAX_OPTIONAL_FIELDS` / `MAX_MOUNT_OPTIONS` | consts | 8 MiB input, 16384 entries, 128 optional fields, 256 options per field |
| `unescape_octal(s)` | fn | decodes kernel `\NNN` octal escapes |
| `parse_mountinfo(content)` | fn | fails `{ MountError }` (`Parse`) on malformed lines |
| `parse_proc_mounts(content)` | fn | 6-column format mapped onto `MountEntry` |
| `parse_fstab(content)` | fn | skips comments/blanks; `dump`/`pass` optional |
| `Mounts` | service | `is_available`, `list_mounts`, `find_mount`, `is_mounted`, `find_by_fstype`, `find_by_source` (plus free `needs { Mounts }` helpers of the same names) |
| `Mounts.Live` | layer | bounded `/proc/self/mountinfo` read via `std.sys.Fs`; `find_mount` canonicalizes via `Fs.resolve` and verifies `stat` device; `Unsupported` off Linux |
| `Mounts.Memory(entries)` | layer | deterministic snapshot, lookups inside the lock; same semantics everywhere |
| `find_mount_in` / `is_mounted_in` / `find_by_fstype_in` / `find_by_source_in` | fns | pure lookups over a pre-parsed entry list |
