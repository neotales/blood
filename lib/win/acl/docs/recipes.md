# neotales.win.acl recipes

Provide `neotales.win.acl.Native` plus `Acl.Live` for native operations on Windows, or `Acl.Memory(current_sid)` for deterministic tests on any platform (the free functions talk to `Native` directly; the service methods are the shape application code should use). Off Windows the live operations fail with `AclError.UnsupportedPlatform`, while `is_supported()` (a pure target check) and every SDDL helper still work.

## Restrict a path to its owner

`Acl.set_owner_only(path)` makes the path private to the current user and SYSTEM under a protected DACL, the Windows equivalent of Unix mode `0600`.

```blood
pub fn restrict() -> () needs { neotales.win.acl.Acl } fails { neotales.win.acl.AclError } {
    neotales.win.acl.Acl.set_owner_only("C:\secret.txt")?
}
```

## Make a path read-only for its owner

`set_owner_read_only` keeps SYSTEM at full control while the owner loses write access.

```blood
pub fn readonly() -> () needs { neotales.win.acl.Acl } fails { neotales.win.acl.AclError } {
    neotales.win.acl.Acl.set_owner_read_only("C:\secret.txt")?
    assert neotales.win.acl.Acl.is_owner_only("C:\secret.txt")?
}
```

## Read a security descriptor

`get_sddl` returns a `SecurityDescriptor` split into `owner_sid`, `group_sid`, `dacl_sddl`, and `full_sddl`. `current_user_sid` reports the caller SID string.

```blood
pub fn read() -> neotales.win.acl.SecurityDescriptor needs { neotales.win.acl.Acl } fails { neotales.win.acl.AclError } {
    neotales.win.acl.Acl.get_sddl("C:\secret.txt")?
}
```

## Replace a DACL from SDDL text

`set_dacl_sddl(path, sddl, protected)` takes the `D:` section text. When `protected` is true the new DACL blocks parent inheritance. On the memory layer, setting a DACL for an unknown path creates a remembered entry owned by `current_sid`; `Live` instead fails with `NotFound` for a missing file.

```blood
pub fn replace() -> () needs { neotales.win.acl.Acl } fails { neotales.win.acl.AclError } {
    neotales.win.acl.Acl.set_dacl_sddl("C:\secret.txt", "D:P(A;OICI;FA;;;WD)", true)?
}
```

## Build DACLs with the pure builders

`Ace.allow(trustee_sid, rights, inheritance)` and `Ace.deny(...)` build entries, `Ace.to_sddl(ace)` renders one, and `Dacl.new(protected)` starts an empty DACL. Rights constants include `GENERIC_ALL`, `GENERIC_READ`, `GENERIC_WRITE`, `GENERIC_EXECUTE`, `FILE_ALL_ACCESS`, `FILE_GENERIC_READ`, `FILE_GENERIC_WRITE`, `FILE_GENERIC_EXECUTE`, `DELETE`, `READ_CONTROL`, `WRITE_DAC`, and `WRITE_OWNER`; inheritance constants include `OBJECT_INHERIT`, `CONTAINER_INHERIT`, `INHERIT_ONLY`, `INHERITED`, and `NO_PROPAGATE`.

```blood
pub fn build_dacl(sid: str) -> neotales.win.acl.Dacl {
    neotales.win.acl.Dacl { protected: true, aces: [neotales.win.acl.Ace.allow(sid, neotales.win.acl.FILE_ALL_ACCESS, neotales.win.acl.OBJECT_INHERIT)] }
}
```

## Parse and render full descriptors

`SecurityDescriptor.from_sddl(full)` splits owner, group, and DACL sections, and `sd.dacl()` returns the parsed `Dacl`. `Dacl.to_sddl(dacl)` renders back, and `Dacl.is_private(dacl, owner_sid)` checks privacy.

```blood
pub fn parse_sd(full: str, owner: str) -> bool fails { neotales.win.acl.AclError } {
    let sd = neotales.win.acl.SecurityDescriptor.from_sddl(full)?
    sd.dacl()?.is_private(owner)
}
```

## Check SIDs and privacy directly

`is_valid_sid`, `is_trusted_system_sid`, `is_sddl_private(sddl, owner_sid)`, `Dacl.is_private_to(dacl, owner, current)`, and the well-known sid constants `SYSTEM_SID`, `ADMINISTRATORS_SID`, and `EVERYONE_SID` are all pure Blood.

```blood
pub fn trusted() -> bool {
    neotales.win.acl.is_trusted_system_sid(neotales.win.acl.SYSTEM_SID)
}
```
