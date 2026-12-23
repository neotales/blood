/* Windows implementation for lib/win/acl.
 *
 * Error-code protocol shared with the Blood wrappers (and the Unix
 * stub in win_acl_stub.c):
 *   >= 0  success; for the string-producing calls, the byte length
 *         written to the caller's buffer (for set_dacl_sddl, 0)
 *   -1    unsupported platform      -2  not found
 *   -3    access denied             -4  invalid path
 *   -5    invalid SDDL              -6  invalid SID
 *   <= -1000  -(1000 + Win32 error code), decoded as SystemError
 *
 * Inputs arrive as UTF-8 bytes with an explicit length (no NUL
 * assumption); output SDDL/SID text is ASCII and is written without
 * a terminating NUL, the length in the return value. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <aclapi.h>
#include <sddl.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

static int map_error(DWORD err, int fallback) {
    if (err == ERROR_FILE_NOT_FOUND || err == ERROR_PATH_NOT_FOUND) {
        return -2;
    }
    if (err == ERROR_ACCESS_DENIED) {
        return -3;
    }
    if (err == ERROR_INVALID_PARAMETER) {
        return fallback;
    }
    return -(1000 + (int)err);
}

/* Convert a length-delimited UTF-8 string to a NUL-terminated wide
 * string. Returns 0 on success (caller frees *out). */
static int utf8_to_wide(const char *src, size_t len, wchar_t **out) {
    int need = MultiByteToWideChar(CP_UTF8, 0, src, (int)len, NULL, 0);
    wchar_t *wide;
    int got;
    if (need <= 0) {
        return -1;
    }
    wide = (wchar_t *)malloc(((size_t)need + 1) * sizeof(wchar_t));
    if (wide == NULL) {
        return -1;
    }
    got = MultiByteToWideChar(CP_UTF8, 0, src, (int)len, wide, need);
    if (got <= 0) {
        free(wide);
        return -1;
    }
    wide[got] = L'\0';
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

int blood_win_acl_supported(void) { return 1; }

int blood_win_acl_get_sddl(const char *path, size_t path_len, char *out,
                           size_t out_cap) {
    wchar_t *wide_path = NULL;
    PSECURITY_DESCRIPTOR sd = NULL;
    PSID owner = NULL;
    PSID group = NULL;
    PACL dacl = NULL;
    LPWSTR text = NULL;
    DWORD text_len = 0;
    DWORD rc;
    size_t i;
    int result;

    if (path == NULL || path_len == 0 || has_embedded_nul(path, path_len)) {
        return -4;
    }
    if (out == NULL || out_cap == 0) {
        return -(1000 + (int)ERROR_INVALID_PARAMETER);
    }
    if (utf8_to_wide(path, path_len, &wide_path) != 0) {
        return -4;
    }

    rc = GetNamedSecurityInfoW(
        wide_path, SE_FILE_OBJECT,
        OWNER_SECURITY_INFORMATION | GROUP_SECURITY_INFORMATION |
            DACL_SECURITY_INFORMATION,
        &owner, &group, NULL, &dacl, &sd);
    /* owner/group/dacl point into sd; only sd itself is freed. */
    (void)owner;
    (void)group;
    (void)dacl;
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

    /* text_len includes the terminating NUL; SDL text is ASCII. */
    if (text_len == 0 || (size_t)text_len > out_cap) {
        result = -(1000 + (int)ERROR_INSUFFICIENT_BUFFER);
        LocalFree(text);
        LocalFree(sd);
        free(wide_path);
        return result;
    }
    for (i = 0; i + 1 < (size_t)text_len; i++) {
        out[i] = (char)text[i];
    }
    result = (int)(text_len - 1);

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
    DWORD rc;
    DWORD info;
    int result = 0;

    if (path == NULL || path_len == 0 || has_embedded_nul(path, path_len)) {
        return -4;
    }
    if (sddl == NULL || sddl_len == 0 || has_embedded_nul(sddl, sddl_len)) {
        return -5;
    }
    if (utf8_to_wide(path, path_len, &wide_path) != 0) {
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

    /* SetNamedSecurityInfoW wants the DACL itself, not the whole
     * security descriptor; it points into sd, which is freed below
     * after the call has consumed it. */
    {
        PACL dacl = NULL;
        BOOL dacl_present = FALSE;
        BOOL dacl_defaulted = FALSE;
        if (!GetSecurityDescriptorDacl(sd, &dacl_present, &dacl,
                                       &dacl_defaulted)) {
            result = map_error(GetLastError(), -5);
            LocalFree(sd);
            free(wide_sddl);
            free(wide_path);
            return result;
        }
        (void)dacl_present;
        (void)dacl_defaulted;

        info = DACL_SECURITY_INFORMATION;
        if (prot) {
            info |= PROTECTED_DACL_SECURITY_INFORMATION;
        }
        rc = SetNamedSecurityInfoW(wide_path, SE_FILE_OBJECT, info, NULL,
                                   NULL, dacl, NULL);
    }
    if (rc != ERROR_SUCCESS) {
        result = map_error(rc, -5);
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
    LPWSTR text = NULL;
    TOKEN_USER *user = NULL;
    size_t i = 0;
    int result;

    if (out == NULL || out_cap == 0) {
        return -(1000 + (int)ERROR_INVALID_PARAMETER);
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
    buffer = malloc(needed > 0 ? needed : sizeof(DWORD));
    if (buffer == NULL) {
        CloseHandle(token);
        return -(1000 + (int)ERROR_NOT_ENOUGH_MEMORY);
    }
    user = (TOKEN_USER *)buffer;
    if (!GetTokenInformation(token, TokenUser, buffer, needed, &needed)) {
        result = map_error(GetLastError(), -3);
        free(buffer);
        CloseHandle(token);
        return result;
    }
    CloseHandle(token);

    if (!ConvertSidToStringSidW(user->User.Sid, &text)) {
        result = map_error(GetLastError(), -6);
        free(buffer);
        return result;
    }
    while (text[i] != L'\0') {
        if (i + 1 >= out_cap) {
            LocalFree(text);
            free(buffer);
            return -(1000 + (int)ERROR_INSUFFICIENT_BUFFER);
        }
        out[i] = (char)text[i];
        i++;
    }
    result = (int)i;

    LocalFree(text);
    free(buffer);
    return result;
}
