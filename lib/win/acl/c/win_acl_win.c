/* Windows implementation for lib/win/acl.
 *
 * Error-code protocol shared with the Blood wrappers (and the Unix
 * stub in win_acl_stub.c):
 *   >= 0  success; for the string-producing calls, the byte length
 *         written to the caller's buffer (for set_dacl_sddl, 0)
 *   -1    unsupported platform      -2  not found
 *   -3    access denied             -4  invalid path (including a
 *         refused reparse point)    -5  invalid SDDL
 *   -6    invalid SID
 *   <= -1000  -(1000 + Win32 error code), decoded as SystemError.
 *         Codes above INT_MAX-1000 saturate instead of overflowing.
 *
 * Inputs arrive as UTF-8 bytes with an explicit length (no NUL
 * assumption); output SDDL/SID text is ASCII and is written without
 * a terminating NUL, the length in the return value.
 *
 * Security operations are handle-based: the target is opened with
 * CreateFileW(FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT),
 * reparse points (symlinks/junctions) are refused, and
 * GetSecurityInfo/SetSecurityInfo act on that handle, so a pathname
 * swap between open and use cannot redirect the ACL change (no
 * TOCTOU). A NULL DACL (dacl_present false or a NULL ACL pointer,
 * e.g. from `D:NO_ACCESS_CONTROL`) is refused outright: installing
 * one would grant Everyone unrestricted access. Extended-length
 * `\\?\` paths are passed through untouched so long paths keep
 * working; the handle-based APIs accept them natively. */
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0600
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <aclapi.h>
#include <sddl.h>
#include <limits.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

/* -(1000 + err) saturated so the result always fits a signed int
 * and never wraps to a positive (success-looking) value. */
static int win32_code(DWORD err) {
    const DWORD limit = (DWORD)INT_MAX - 1000u;
    DWORD clamped = err > limit ? limit : err;
    return -1000 - (int)clamped;
}

/* Map a Win32 error onto the shared protocol. `fallback` is the
 * named code for ERROR_INVALID_PARAMETER, whose meaning depends on
 * the failing call: path/open failures pass -4 (InvalidPath) and
 * SDDL conversion failures pass -5 (InvalidSddl), so a bad path is
 * never misreported as malformed SDDL. Codes with an unambiguous
 * meaning map to their named code regardless of context. */
static int map_error(DWORD err, int fallback) {
    switch (err) {
    case ERROR_FILE_NOT_FOUND:
    case ERROR_PATH_NOT_FOUND:
        return -2;
    case ERROR_ACCESS_DENIED:
        return -3;
    case ERROR_INVALID_NAME:
    case ERROR_BAD_PATHNAME:
    case ERROR_FILENAME_EXCED_RANGE:
        return -4;
    case ERROR_INVALID_ACL:
    case ERROR_INVALID_SECURITY_DESCR:
        return -5;
    case ERROR_INVALID_SID:
        return -6;
    case ERROR_INVALID_PARAMETER:
        return fallback;
    default:
        return win32_code(err);
    }
}

/* Convert a length-delimited UTF-8 string to a NUL-terminated wide
 * string. Fails closed on invalid UTF-8 (MB_ERR_INVALID_CHARS, like
 * every sibling lib/win shim) instead of silently substituting
 * U+FFFD, and refuses lengths that would overflow int. Returns 0 on
 * success (caller frees *out). */
static int utf8_to_wide(const char *src, size_t len, wchar_t **out) {
    int need;
    wchar_t *wide;
    int got;
    if (len > (size_t)INT_MAX) {
        return -1;
    }
    need = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, src,
                               (int)len, NULL, 0);
    if (need <= 0 || need >= INT_MAX) {
        return -1;
    }
    wide = (wchar_t *)malloc(((size_t)need + 1) * sizeof(wchar_t));
    if (wide == NULL) {
        return -1;
    }
    got = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, src,
                              (int)len, wide, need);
    if (got <= 0) {
        free(wide);
        return -1;
    }
    wide[got] = L'\0';
    *out = wide;
    return 0;
}

/* Convert a length-delimited UTF-8 path to a NUL-terminated wide
 * string for the handle-based APIs. Forward slashes become
 * backslashes for ordinary paths; extended-length paths (`\\?\`,
 * `\\.\`) are left completely untouched (no prefix stripping, no
 * slash conversion) so paths over MAX_PATH and literal trailing
 * dot/space names keep their meaning. Returns 0 on success (caller
 * frees *out). */
static int path_to_wide(const char *src, size_t len, wchar_t **out) {
    wchar_t *wide = NULL;
    size_t i;
    int extended = 0;

    if (utf8_to_wide(src, len, &wide) != 0) {
        return -1;
    }
    if (wide[0] == L'\\' && wide[1] == L'\\' &&
        (wide[2] == L'?' || wide[2] == L'.') && wide[3] == L'\\') {
        extended = 1;
    }
    if (!extended) {
        for (i = 0; wide[i] != L'\0'; i++) {
            if (wide[i] == L'/') {
                wide[i] = L'\\';
            }
        }
    }
    *out = wide;
    return 0;
}

static int has_embedded_nul(const char *s, size_t len) {
    size_t i;
    for (i = 0; i < len; i++) {
        if (s[i] == '\0') {
            return 1;
        }
    }
    return 0;
}

/* Open `path` for a security-info operation without following
 * reparse points. Returns 0 and stores the handle on success;
 * cleanup/refusal failures yield a shared-protocol code: a reparse
 * point (symlink/junction) is refused with -4 (InvalidPath) so the
 * operation can never silently rewrite the link target's DACL. The
 * caller closes *out_handle. */
static int open_security_handle(const wchar_t *path, DWORD access,
                                HANDLE *out_handle) {
    BY_HANDLE_FILE_INFORMATION finfo;
    HANDLE handle;
    DWORD err;

    handle = CreateFileW(path, access,
                         FILE_SHARE_READ | FILE_SHARE_WRITE |
                             FILE_SHARE_DELETE,
                         NULL, OPEN_EXISTING,
                         FILE_FLAG_BACKUP_SEMANTICS |
                             FILE_FLAG_OPEN_REPARSE_POINT,
                         NULL);
    if (handle == INVALID_HANDLE_VALUE) {
        return map_error(GetLastError(), -4);
    }
    if (!GetFileInformationByHandle(handle, &finfo)) {
        err = GetLastError();
        CloseHandle(handle);
        return map_error(err, -4);
    }
    if ((finfo.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
        CloseHandle(handle);
        return -4;
    }
    *out_handle = handle;
    return 0;
}

/* Rebuild `dacl` in Windows canonical order (four passes):
 *   1. explicit deny   (AceFlags & INHERITED_ACE) == 0, ACCESS_DENIED
 *   2. explicit allow  (AceFlags & INHERITED_ACE) == 0, ACCESS_ALLOWED
 *   3. inherited deny  (AceFlags & INHERITED_ACE) != 0, ACCESS_DENIED
 *   4. inherited allow (AceFlags & INHERITED_ACE) != 0, ACCESS_ALLOWED
 * Other ACE types keep their relative order in a final pass.
 * Windows evaluates ACEs in
 * order, so an allow listed before a deny can silently bypass that
 * deny; non-canonical DACLs also draw warnings from security
 * tooling. The rebuilt ACL uses the source DACL's revision. On
 * success returns 0 and stores a malloc'd ACL buffer in *out_buf
 * (caller frees) and its pointer in *out_acl; on failure returns
 * the Win32 error code. AddAce copies each ACE, so the source DACL
 * may be freed independently. */
static DWORD canonicalize_dacl(PACL dacl, void **out_buf, PACL *out_acl) {
    DWORD buf_size = dacl->AclSize;
    BYTE *buf;
    DWORD pass;
    DWORD idx;

    if (buf_size < (DWORD)sizeof(ACL)) {
        buf_size = (DWORD)sizeof(ACL);
    }
    buf = (BYTE *)malloc((size_t)buf_size);
    if (buf == NULL) {
        return ERROR_NOT_ENOUGH_MEMORY;
    }
    if (!InitializeAcl((PACL)buf, buf_size, dacl->AclRevision)) {
        DWORD err = GetLastError();
        free(buf);
        return err != ERROR_SUCCESS ? err : ERROR_INVALID_ACL;
    }
    for (pass = 0; pass < 5; pass++) {
        for (idx = 0; idx < dacl->AceCount; idx++) {
            ACE_HEADER *ace = NULL;
            DWORD want;
            int inherited;
            if (!GetAce(dacl, idx, (LPVOID *)&ace)) {
                DWORD err = GetLastError();
                free(buf);
                return err != ERROR_SUCCESS ? err : ERROR_INVALID_ACL;
            }
            inherited = (ace->AceFlags & INHERITED_ACE) != 0;
            if (!inherited && ace->AceType == ACCESS_DENIED_ACE_TYPE) {
                want = 0;
            } else if (!inherited && ace->AceType == ACCESS_ALLOWED_ACE_TYPE) {
                want = 1;
            } else if (inherited && ace->AceType == ACCESS_DENIED_ACE_TYPE) {
                want = 2;
            } else if (inherited && ace->AceType == ACCESS_ALLOWED_ACE_TYPE) {
                want = 3;
            } else {
                want = 4; /* other ACE types last, preserved */
            }
            if (want != pass) {
                continue;
            }
            if (!AddAce((PACL)buf, dacl->AclRevision, (DWORD)-1, ace,
                        ace->AceSize)) {
                DWORD err = GetLastError();
                free(buf);
                return err != ERROR_SUCCESS ? err : ERROR_INVALID_ACL;
            }
        }
    }
    *out_buf = buf;
    *out_acl = (PACL)buf;
    return ERROR_SUCCESS;
}

int blood_win_acl_supported(void) { return 1; }

int blood_win_acl_get_sddl(const char *path, size_t path_len, char *out,
                           size_t out_cap) {
    wchar_t *wide_path = NULL;
    HANDLE handle = NULL;
    PSECURITY_DESCRIPTOR sd = NULL;
    PSID owner = NULL;
    PSID group = NULL;
    PACL dacl = NULL;
    LPWSTR text = NULL;
    DWORD text_len = 0;
    DWORD rc;
    size_t i;
    int result;
    int open_rc;

    if (path == NULL || path_len == 0 || has_embedded_nul(path, path_len)) {
        return -4;
    }
    if (out == NULL || out_cap == 0) {
        return win32_code(ERROR_INVALID_PARAMETER);
    }
    if (out_cap > (size_t)INT_MAX) {
        return win32_code(ERROR_INVALID_PARAMETER);
    }
    if (path_to_wide(path, path_len, &wide_path) != 0) {
        return -4;
    }
    open_rc = open_security_handle(wide_path, READ_CONTROL, &handle);
    if (open_rc != 0) {
        free(wide_path);
        return open_rc;
    }

    rc = GetSecurityInfo(handle, SE_FILE_OBJECT,
                         OWNER_SECURITY_INFORMATION |
                             GROUP_SECURITY_INFORMATION |
                             DACL_SECURITY_INFORMATION,
                         &owner, &group, &dacl, NULL, &sd);
    /* owner/group/dacl point into sd; only sd itself is freed. The
     * handle is no longer needed once the descriptor is copied. */
    (void)owner;
    (void)group;
    (void)dacl;
    CloseHandle(handle);
    if (rc != ERROR_SUCCESS) {
        result = map_error(rc, -4);
        free(wide_path);
        return result;
    }

    if (!ConvertSecurityDescriptorToStringSecurityDescriptorW(
            sd, SDDL_REVISION_1,
            OWNER_SECURITY_INFORMATION | GROUP_SECURITY_INFORMATION |
                DACL_SECURITY_INFORMATION,
            &text, &text_len)) {
        result = map_error(GetLastError(), -5);
        LocalFree(sd);
        free(wide_path);
        return result;
    }

    (void)text_len;
    i = 0;
    while (text[i] != L'\0') {
        if (text[i] > 0x7F) {
            /* SDDL output is ASCII by construction; refuse to
             * silently truncate a non-ASCII code unit. */
            LocalFree(text);
            LocalFree(sd);
            free(wide_path);
            return -5;
        }
        if (i >= out_cap) {
            result = win32_code(ERROR_INSUFFICIENT_BUFFER);
            LocalFree(text);
            LocalFree(sd);
            free(wide_path);
            return result;
        }
        out[i] = (char)text[i];
        i++;
    }
    result = (int)i;

    LocalFree(text);
    LocalFree(sd);
    free(wide_path);
    return result;
}

int blood_win_acl_set_dacl_sddl(const char *path, size_t path_len,
                                const char *sddl, size_t sddl_len,
                                int prot) {
    wchar_t *wide_path = NULL;
    wchar_t *wide_sddl = NULL;
    PSECURITY_DESCRIPTOR sd = NULL;
    void *canon_buf = NULL;
    PACL canon_acl = NULL;
    HANDLE handle = NULL;
    DWORD rc;
    DWORD info;
    int result = 0;
    int open_rc;

    if (path == NULL || path_len == 0 || has_embedded_nul(path, path_len)) {
        return -4;
    }
    if (sddl == NULL || sddl_len == 0 || has_embedded_nul(sddl, sddl_len)) {
        return -5;
    }
    if (path_to_wide(path, path_len, &wide_path) != 0) {
        return -4;
    }
    if (utf8_to_wide(sddl, sddl_len, &wide_sddl) != 0) {
        free(wide_path);
        return -5;
    }

    /* Takes (string, revision, &sd, &size) only; the SDDL string
     * itself selects the DACL. */
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(
            wide_sddl, SDDL_REVISION_1, &sd, NULL)) {
        result = map_error(GetLastError(), -5);
        free(wide_sddl);
        free(wide_path);
        return result;
    }

    /* SetSecurityInfo wants the DACL itself, not the whole security
     * descriptor; it points into sd, which is freed below after the
     * call has consumed it. A missing or NULL DACL is refused: on
     * Windows a NULL DACL grants Everyone unrestricted access,
     * unlike an empty DACL which denies everyone. */
    {
        PACL dacl = NULL;
        BOOL dacl_present = FALSE;
        BOOL dacl_defaulted = FALSE;
        DWORD canon_err;

        if (!GetSecurityDescriptorDacl(sd, &dacl_present, &dacl,
                                       &dacl_defaulted)) {
            LocalFree(sd);
            free(wide_sddl);
            free(wide_path);
            return map_error(GetLastError(), -5);
        }
        (void)dacl_defaulted;
        if (!dacl_present || dacl == NULL) {
            LocalFree(sd);
            free(wide_sddl);
            free(wide_path);
            return -5;
        }

        canon_err = canonicalize_dacl(dacl, &canon_buf, &canon_acl);
        if (canon_err != ERROR_SUCCESS) {
            LocalFree(sd);
            free(wide_sddl);
            free(wide_path);
            return map_error(canon_err, -5);
        }
    }

    /* READ_CONTROL | WRITE_DAC: the protected/unprotected flags
     * below require WRITE_DAC on the object. */
    open_rc = open_security_handle(wide_path,
                                   READ_CONTROL | WRITE_DAC, &handle);
    if (open_rc != 0) {
        free(canon_buf);
        LocalFree(sd);
        free(wide_sddl);
        free(wide_path);
        return open_rc;
    }

    /* prot clears or sets SE_DACL_PROTECTED explicitly: without
     * UNPROTECTED_DACL_SECURITY_INFORMATION, prot == 0 would leave
     * any existing parent-inheritance block in place. An invalid
     * parameter here is a path/handle failure, not bad SDDL (the
     * SDDL was already validated by conversion above), so the
     * fallback is -4. */
    info = DACL_SECURITY_INFORMATION |
           (prot ? PROTECTED_DACL_SECURITY_INFORMATION
                 : UNPROTECTED_DACL_SECURITY_INFORMATION);
    rc = SetSecurityInfo(handle, SE_FILE_OBJECT, info, NULL, NULL,
                         canon_acl, NULL);
    CloseHandle(handle);
    free(canon_buf);
    if (rc != ERROR_SUCCESS) {
        result = map_error(rc, -4);
    }

    LocalFree(sd);
    free(wide_sddl);
    free(wide_path);
    return result;
}

int blood_win_acl_current_user_sid(char *out, size_t out_cap) {
    HANDLE token = NULL;
    void *buffer = NULL;
    DWORD needed = 0;
    DWORD alloc_size = 0;
    LPWSTR text = NULL;
    TOKEN_USER *user = NULL;
    size_t i = 0;
    int result;

    if (out == NULL || out_cap == 0) {
        return win32_code(ERROR_INVALID_PARAMETER);
    }
    if (out_cap > (size_t)INT_MAX) {
        return win32_code(ERROR_INVALID_PARAMETER);
    }
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) {
        return map_error(GetLastError(), -3);
    }
    if (!GetTokenInformation(token, TokenUser, NULL, 0, &needed) &&
        GetLastError() != ERROR_INSUFFICIENT_BUFFER) {
        result = map_error(GetLastError(), -3);
        CloseHandle(token);
        return result;
    }
    /* A TOKEN_USER is larger than the DWORD probe above; never hand
     * GetTokenInformation a buffer too small to describe a SID. */
    alloc_size = needed;
    if (alloc_size < (DWORD)sizeof(TOKEN_USER)) {
        alloc_size = (DWORD)sizeof(TOKEN_USER);
    }
    buffer = malloc((size_t)alloc_size);
    if (buffer == NULL) {
        CloseHandle(token);
        return win32_code(ERROR_NOT_ENOUGH_MEMORY);
    }
    user = (TOKEN_USER *)buffer;
    needed = alloc_size;
    if (!GetTokenInformation(token, TokenUser, buffer, alloc_size,
                             &needed)) {
        result = map_error(GetLastError(), -3);
        free(buffer);
        CloseHandle(token);
        return result;
    }
    CloseHandle(token);

    if (needed < (DWORD)sizeof(TOKEN_USER) || user->User.Sid == NULL ||
        !IsValidSid(user->User.Sid)) {
        free(buffer);
        return -6;
    }

    if (!ConvertSidToStringSidW(user->User.Sid, &text)) {
        result = map_error(GetLastError(), -6);
        free(buffer);
        return result;
    }
    while (text[i] != L'\0') {
        if (text[i] > 0x7F) {
            LocalFree(text);
            free(buffer);
            return -6;
        }
        if (i >= out_cap) {
            LocalFree(text);
            free(buffer);
            return win32_code(ERROR_INSUFFICIENT_BUFFER);
        }
        out[i] = (char)text[i];
        i++;
    }
    result = (int)i;

    LocalFree(text);
    free(buffer);
    return result;
}
