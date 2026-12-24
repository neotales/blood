# neotales.win.acl

Windows filesystem ACL (DACL/SDDL) management for `neotales/blood`:
read a file's security descriptor as SDDL, replace its DACL, make a
file private to its owner (the Windows equivalent of Unix mode
`0600`/`0700`), and make it owner-read-only. Pure-Blood SDDL
builders, parsers, and privacy checks run on Linux, macOS, and
Windows; the native calls behind them are Windows-only and fail
cleanly with `AclError.UnsupportedPlatform` elsewhere. Written for
Blood 0.0.19.

> **Handle with care.** `set_owner_only` replaces a file's DACL
> with a protected one granting only the current user and SYSTEM.
> That is the point for secret files and key material, but it also
> removes every other account's access, including Administrators
> (the owner keeps full control, including `WRITE_DAC`, so access
> can be restored). Test on copies before pointing it at anything
> that matters.

## Install

This package lives at `lib/win/acl` in the `neotales/blood`
workspace (`package.blood` declares `neotales.win.acl` 0.1.0).
Consume it from another Blood project with:

```sh
blood pkg add github:neotales/blood@v0.1.0 --path lib/win/acl
```

Because the native layer is FFI, the dependency entry must allow it:

```blood
Dep { name: "neotales.win.acl", allow_ffi: true }
```

All symbols live in the `neotales.win.acl` namespace. Examples below
are written as a consumer in another namespace would write them.

### Wiring the native service

The native Windows calls sit behind an `extern service`, so a root
(`main` or a test) wires it once with `provide`:

```blood
provide { neotales.win.acl.Native } {
    // neotales.win.acl.set_owner_only(path)?
}
```

The pure-Blood helpers (`Dacl`, `SecurityDescriptor`, `AclStore`,
`is_sddl_private`, the rights constants) need no wiring and work
on every OS. On Linux/macOS the package links `c/win_acl_stub.c`,
whose entry points return the unsupported code; on Windows it
links `c/win_acl_win.c` against `advapi32`. Both expose the same
`blood_win_acl_*` symbols declared in `package.blood`.

### The `Acl` service layers

Like the other platform packages (`win/reg`, `win/cred`,
`win/accounts`, `win/service`, `win/scheduler`, `os/keyring`, ...),
the operations are also exposed as a Blood `service Acl` with two
layers, so application code has one call shape regardless of which
backing it runs over:

- `Acl.Live` — every operation delegates to the native free
  functions. It needs `Native` wired alongside it.
- `Acl.Memory(current_sid)` — a deterministic in-memory store
  backed by an `AclStore` behind a mutex, reporting `current_sid`
  as the current user. It works on every OS, so ACL logic can be
  tested off Windows. `current_sid` is not validated at
  construction: an invalid value is reported verbatim by
  `current_user_sid()` and only fails with `InvalidSid` when an
  operation must use it (building an owner-only SDDL, or seeding
  an unknown path). One documented divergence: setting a DACL
  for a path the store does not know creates a remembered entry
  owned by `current_sid` (mirroring `RegStore.Memory`'s implicit
  key creation), so tests can round-trip without a seeding
  operation; `Live` fails with `NotFound` for a missing file.

```blood
test "service layers" {
    // In-memory: identical validation, builders, and privacy checks.
    provide { neotales.win.acl.Acl.Memory("S-1-5-21-1001") } {
        assert neotales.win.acl.Acl.current_user_sid()? == "S-1-5-21-1001"
        neotales.win.acl.Acl.set_owner_only("C:\\secret.txt")?
        assert neotales.win.acl.Acl.is_owner_only("C:\\secret.txt")?
        assert neotales.win.acl.Acl.get_sddl("C:\\secret.txt")?.owner_sid == "S-1-5-21-1001"
    }
    // Native: needs the Native extern service alongside it, and
    // fails with UnsupportedPlatform off Windows.
    provide { neotales.win.acl.Native, neotales.win.acl.Acl.Live } {
        // neotales.win.acl.Acl.set_owner_only(path)?
    }
}
```

The existing free functions (`get_sddl`, `set_owner_only`, ...)
are unchanged and still talk to `Native` directly.

## Concepts

A **DACL** is an ordered list of **ACEs**. Each ACE allows or
denies a rights bitmask (`u32`) to one trustee — a SID string such
as `S-1-5-21-...` or a well-known alias (`SY` SYSTEM, `BA`
Administrators, `BU` Users, `AU` Authenticated Users, `WD`
Everyone) — with inheritance flags. A DACL may be **protected**,
which blocks parent-container inheritance. In SDDL text a DACL
looks like:

```text
D:P(A;OICI;FA;;;S-1-5-21-1001)(A;OICI;FA;;;SY)
```

`(A;OICI;FA;;;SID)` is an allow ACE: inheritable by objects and
containers (`OI`+`CI`), full file access (`FA`), no object/inherit
GUIDs, trustee `SID`. The leading `P` after `D:` marks the DACL
protected. Rights and inheritance are plain `u32` bitmasks —
Blood has no operator overloading, so a wrapper type could not
combine them with `|`; use the named constants
(`neotales.win.acl.FILE_ALL_ACCESS`, `neotales.win.acl.OBJECT_INHERIT`, ...) and
combine with `|`.

## Examples

These snippets are the same shapes the test suite runs
(`src/win_acl_tests.blood`); tests infer their `fails` row, so `?`
works directly inside a test block.

### 1. Build the owner-only and read-only DACLs

`Dacl.owner_only_sddl` grants the user and SYSTEM full control
under a protected, inheritable DACL. `owner_read_only_sddl` drops
the user to generic file read (`FR`). Both validate the SID
(numeric or alias) and fail with `InvalidSid` otherwise.

```blood
let uid = "S-1-5-21-1001"
assert neotales.win.acl.Dacl.owner_only_sddl(uid)? ==
    "D:P(A;OICI;FA;;;S-1-5-21-1001)(A;OICI;FA;;;SY)"
assert neotales.win.acl.Dacl.owner_read_only_sddl(uid)? ==
    "D:P(A;OICI;FR;;;S-1-5-21-1001)(A;OICI;FA;;;SY)"
```

The value forms, `Dacl.owner_only(uid)?` and
`Dacl.owner_read_only(uid)?`, return a `Dacl` you can extend
before rendering with `.to_sddl()`.

### 2. Build, render, and parse a DACL by hand

```blood
let dacl = neotales.win.acl.Dacl {
    protected: true,
    aces: [
        neotales.win.acl.Ace.deny("BU", neotales.win.acl.GENERIC_READ | neotales.win.acl.DELETE, neotales.win.acl.INHERIT_ONLY),
        neotales.win.acl.Ace.allow("S-1-5-21-1001", neotales.win.acl.FILE_ALL_ACCESS,
            neotales.win.acl.OBJECT_INHERIT | neotales.win.acl.CONTAINER_INHERIT),
    ],
}
let text = dacl.to_sddl()
assert text == "D:P(D;IO;GRSD;;;BU)(A;OICI;FA;;;S-1-5-21-1001)"
let parsed = neotales.win.acl.Dacl.from_sddl(text)?
assert parsed == dacl
```

Rights render greedily from the named masks (`GA`, `GR`, `FA`,
`FR`, `RC`, `SD` for `DELETE`, ...); bits with no named code fall
back to a hex remainder, which the parser reads back. Parsing
requires a `D:` section: a full security descriptor is accepted
(its `D:` section is used), but a bare ACE list and an `O:`/`S:`-only
descriptor fail with `InvalidSddl` — a DACL is never manufactured
from text that named none (on Windows the corresponding NULL DACL
would grant Everyone full control). Only allow/deny ACEs are
supported — audit and other ACE types, unknown rights or
inheritance codes, odd trailing flag characters, and malformed
text fail with `InvalidSddl` (or `InvalidSid` for a bad trustee).
DACL section flags `P`, `AI`, and `AR` are accepted (`AI`/`AR`
auto-inherit flags are ignored).

### 3. Parse a full security descriptor

```blood
let full = "O:S-1-5-21-1001G:S-1-5-21-513D:P(A;ID;FA;;;SY)(A;OICI;FA;;;BA)"
let sd = neotales.win.acl.SecurityDescriptor.from_sddl(full)?
assert sd.owner_sid == "S-1-5-21-1001"
assert sd.group_sid == "S-1-5-21-513"
assert sd.dacl_sddl == "D:P(A;ID;FA;;;SY)(A;OICI;FA;;;BA)"
let dacl = sd.dacl()?
assert dacl.aces[0].inheritance == neotales.win.acl.INHERITED
```

A trailing SACL (`S:`) section is not part of `dacl_sddl`.

### 4. Check whether an SDDL is private

`is_sddl_private(sddl, owner_sid)` is true only for a protected,
non-empty DACL whose ACEs are all allows for the owner plus
optionally SYSTEM/Administrators — never Everyone, Users, or
Authenticated Users, and never a deny ACE. The owner's grant must
be effective on the object itself: an inherit-only (`IO`) or
zero-rights owner ACE does not count, and a broad-group "owner"
(`WD`/`BU`/`AU`/...) never counts. Malformed SDDL is simply not
private. One alias rule applies: Windows abbreviates the local
machine administrator/guest accounts to `LA`/`LG` in SDDL, so `LA`
matches an owner SID only when it is a local-account-shaped
`S-1-5-21-...-500` (at least two domain sub-authorities before the
RID), and `LG` likewise for `...-501`. A SID from another domain
or authority merely ending in `-500`/`-501` (such as `S-1-2-500`)
never matches `LA`/`LG`.

```blood
let uid = "S-1-5-21-1001"
assert neotales.win.acl.is_sddl_private(neotales.win.acl.Dacl.owner_only_sddl(uid)?, uid)
assert !neotales.win.acl.is_sddl_private("D:P(A;OICI;FA;;;WD)(A;OICI;FA;;;S-1-5-21-1001)", uid)
assert !neotales.win.acl.is_sddl_private("D:(A;OICI;FA;;;S-1-5-21-1001)", uid)
```

### 5. Exercise the logic anywhere with the mock store

`AclStore` is an in-memory fake of the native operations: it maps
paths to full SDDL descriptors and applies the same builders and
privacy checks. Use it in tests that must also pass off Windows.

```blood
let store = neotales.win.acl.AclStore.mock()
store.set("C:\\secret.txt", "O:S-1-5-21-1001G:S-1-5-21-513D:P(A;OICI;FA;;;WD)")?
assert !store.is_owner_only("C:\\secret.txt", "S-1-5-21-1001")?
store.set_owner_only("C:\\secret.txt", "S-1-5-21-1001")?
assert store.is_owner_only("C:\\secret.txt", "S-1-5-21-1001")?
assert store.get_sddl("C:\\secret.txt")?.dacl_sddl ==
    "D:P(A;OICI;FA;;;S-1-5-21-1001)(A;OICI;FA;;;SY)"
```

Unknown paths fail with `NotFound`; malformed SDDL is rejected
before the stored entry is touched.

### 6. Apply ACLs to real files (Windows only)

```blood
test "make a file private" {
    provide { neotales.win.acl.Native } {
        if neotales.win.acl.is_supported() {
            neotales.win.acl.set_owner_only(path)?
            assert neotales.win.acl.is_owner_only(path)?
            let sd = neotales.win.acl.get_sddl(path)?
            assert neotales.win.acl.is_sddl_private(sd.full_sddl, neotales.win.acl.current_user_sid()?)
            neotales.win.acl.set_owner_read_only(path)?
            assert neotales.win.acl.get_sddl(path)?.dacl_sddl.contains("FR")
        }
    }
}
```

Off Windows every native call — `get_sddl`, `set_dacl_sddl`,
`set_owner_only`, `set_owner_read_only`, `is_owner_only`,
`current_user_sid` — fails with `AclError.UnsupportedPlatform`
(checked before any path or SDDL validation), while
`is_supported()` returns `false`. The suite's native test does
exactly this round-trip on a real temp file.

## API summary

| Item | Notes |
| --- | --- |
| `AclError` | `UnsupportedPlatform`, `NotFound(str)`, `AccessDenied(str)`, `InvalidPath(str)`, `InvalidSddl(str)`, `InvalidSid(str)`, `SystemError(i32)` (Win32 code). Payloads are generic reasons; they never echo caller paths, SDDL, or SIDs. `AclError.describe(e)` renders one line. |
| `AceType.Allow` / `.Deny` | The two ACE kinds. |
| `GENERIC_ALL` ... `WRITE_OWNER` | `u32` rights masks (generic, file-generic, `DELETE`, `READ_CONTROL`, `WRITE_DAC`, `WRITE_OWNER`). |
| `OBJECT_INHERIT`, `CONTAINER_INHERIT`, `INHERIT_ONLY`, `NO_PROPAGATE`, `INHERITED` | `u32` inheritance flags. |
| `Ace { ace_type, inheritance, rights, trustee_sid }` | Plus `Ace.allow` / `Ace.deny` constructors and `Ace.to_sddl`. |
| `Dacl { protected, aces }` | `Dacl.new`, `to_sddl`, `from_sddl`, `owner_only` / `owner_read_only` (values), `owner_only_sddl` / `owner_read_only_sddl` (text), `is_private`, `is_private_to`. |
| `SecurityDescriptor { owner_sid, group_sid, dacl_sddl, full_sddl }` | `SecurityDescriptor.from_sddl`, `.dacl()`. |
| `is_valid_sid`, `is_trusted_system_sid` | SID/alias validation; trusted means SYSTEM or Administrators. |
| `is_sddl_private(sddl, owner_sid)` | Pure privacy check. |
| `AclStore` | In-memory mock: `new`/`mock`, `set`, `get_sddl`, `set_dacl_sddl`, `set_owner_only`, `set_owner_read_only`, `is_owner_only`, `contains`, `len`. |
| `Acl` service | `Acl.Live` (native, needs `Native`) and `Acl.Memory(current_sid)` (in-memory `AclStore`); operations `current_user_sid()`, `get_sddl(path)`, `set_dacl_sddl(path, sddl, protected)`, `set_owner_only(path)`, `set_owner_read_only(path)`, `is_owner_only(path)`, all `fails { AclError }`. |
| `is_supported()` | Compile-time target check, no wiring needed. |
| `current_user_sid()`, `get_sddl(path)`, `set_dacl_sddl(path, sddl, protected)`, `set_owner_only(path)`, `set_owner_read_only(path)`, `is_owner_only(path)` | Native Windows operations; need `provide { neotales.win.acl.Native }` and fail with `AclError` off Windows. |

Native failures map from the C shim's shared code protocol:
file-not-found/path-not-found to `NotFound` (a missing path passed
to `set_dacl_sddl` reports `NotFound`, never `InvalidSddl`),
access-denied to `AccessDenied`, invalid name/bad pathname/
filename-too-long and `ERROR_INVALID_PARAMETER` from a path or
handle operation to `InvalidPath`, invalid ACL/security-descriptor
and `ERROR_INVALID_PARAMETER` from SDDL conversion to
`InvalidSddl`, `ERROR_INVALID_SID` to `InvalidSid`, and anything
else to `SystemError` carrying the Win32 code.

Writing a DACL never installs a NULL DACL (which would grant
Everyone unrestricted access): SDDL without a `D:` section is
rejected by both the pure parser and the C shim. Deny ACEs are
reordered before allow ACEs when a DACL is written (canonical
order), and `protected == false` explicitly clears
`SE_DACL_PROTECTED` (`UNPROTECTED_DACL_SECURITY_INFORMATION`) so
parent inheritance really resumes.

## Platform notes

- **Windows:** `c/win_acl_win.c` opens the target with
  `CreateFileW` (`FILE_FLAG_BACKUP_SEMANTICS |
  FILE_FLAG_OPEN_REPARSE_POINT`, `READ_CONTROL` to read,
  `READ_CONTROL | WRITE_DAC` to write), refuses reparse points
  (symlinks/junctions fail with `InvalidPath`, so a link target's
  DACL can never be rewritten through the link — no TOCTOU window),
  then uses handle-based `GetSecurityInfo` /
  `SetSecurityInfo` (`DACL_SECURITY_INFORMATION` plus
  `PROTECTED_DACL_SECURITY_INFORMATION` or
  `UNPROTECTED_DACL_SECURITY_INFORMATION`) with
  `ConvertSecurityDescriptorToStringSecurityDescriptorW` /
  `ConvertStringSecurityDescriptorToSecurityDescriptorW`, and
  `OpenProcessToken`/`TokenUser`/`ConvertSidToStringSidW` for the
  current user. Extended-length `\\?\` paths are passed through
  untouched (long paths keep working) instead of being stripped.
  Paths and SDDL cross as UTF-8 and are widened with
  `MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, ...)` so
  invalid UTF-8 fails closed.
- **Linux/macOS:** `c/win_acl_stub.c` returns the unsupported code
  for every entry point. The package still typechecks, lints, and
  tests green; only the native test branch changes.

## Verification

From the repository root:

```sh
blood test lib/win/acl
blood check lib/win/acl
blood lint lib/win/acl
```

The pure-Blood tests (builders, parser, privacy checks, mock
store, and the `Acl.Memory` service layer) run everywhere. The
native tests run the real `set_owner_only` → `get_sddl` →
`is_owner_only` → `set_owner_read_only` round-trip on a temp file
when built for Windows — through both the free functions and
`Acl.Live` — and assert clean `UnsupportedPlatform` failures
otherwise.
