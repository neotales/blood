# neotales.win.acl reference

The package handles Windows discretionary access control lists in two layers: pure-Blood SDDL building, parsing, and privacy checks that run everywhere, and native handle-based `GetSecurityInfo` and `SetSecurityInfo` calls (via `CreateFileW`) behind the `Native` service on Windows. Off Windows the native layer reports `AclError.UnsupportedPlatform`.

## Interface

- Service `Acl` with layers `Acl.Live` (needs `Native`) and `Acl.Memory(current_sid)`, plus methods `current_user_sid`, `get_sddl(path)`, `set_dacl_sddl(path, sddl, protected)`, `set_owner_only(path)`, `set_owner_read_only(path)`, and `is_owner_only(path)`. Free functions over `Native` carry the same names.
- Pure SDDL surface: `Ace.allow`, `Ace.deny`, `Ace.to_sddl`, `AceType`, `Dacl.new`, `Dacl.from_sddl`, `Dacl.to_sddl`, `Dacl.owner_only`, `Dacl.owner_only_sddl`, `Dacl.owner_read_only`, `Dacl.owner_read_only_sddl`, `Dacl.is_private`, `Dacl.is_private_to`, `SecurityDescriptor.from_sddl`, `SecurityDescriptor.dacl`, `is_valid_sid`, `is_trusted_system_sid`, `is_sddl_private`, and `is_supported()`.
- `AclStore` (pure, in-memory): `AclStore.new()`, `AclStore.mock()`, `contains`, `len`, `get_sddl`, `set`, `set_dacl_sddl`, `set_owner_only`, `set_owner_read_only`, and `is_owner_only`, all taking the store explicitly. `SecurityDescriptor` fields: `owner_sid`, `group_sid`, `dacl_sddl`, `full_sddl`.

## Platform access

Pure Blood: SDDL parsing and rendering, SID validation, privacy checks, the rights and inheritance constants, and `AclStore`. OS calls: the `Native` free functions and `Acl.Live` open the path and call the Win32 security APIs; the scratch buffer handed to the shim is capped at `MAX_SDDL_BYTES` (16384).

## Supported vs not yet supported

| Capability | Status |
| --- | --- |
| SDDL build, parse, render, SID checks, and privacy checks | Supported (pure Blood, every platform) |
| Read and write DACLs on Windows files | Supported via `Acl.Live` |
| Deterministic tests on Linux and macOS | Supported via `Acl.Memory(current_sid)` and `AclStore` |
| Native ACL operations off Windows | Not supported; fails with `AclError.UnsupportedPlatform` |
| SACL handling beyond parsing a full descriptor | Not supported; descriptors expose owner, group, and DACL sections |

## Types and errors

- `AclError` variants: `UnsupportedPlatform`, `NotFound(str)`, `AccessDenied(str)`, `InvalidPath(str)`, `InvalidSddl(str)`, `InvalidSid(str)`, and `SystemError(i32)` carrying the Win32 code. Payloads are short generic reasons, never caller input. `describe` returns a one-line message.
- `Ace` fields: `ace_type` (`AceType`), `inheritance`, `rights`, `trustee_sid`. `Dacl` fields: `protected` (blocks parent inheritance, SDDL `P`), `aces` in evaluation order.

An empty or NUL-bearing path fails with `InvalidPath`. Malformed SDDL or an unsupported ACE form fails with `InvalidSddl`, and a malformed SID with `InvalidSid`. The memory layer does not validate `current_sid` at construction; an invalid value is reported verbatim and fails only when an operation must use it.
