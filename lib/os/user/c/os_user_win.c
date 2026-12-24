/* Windows implementation of the os_user native interface.
 *
 * ABI shared with c/os_user_unix.c:
 *   - Input strings arrive as (ptr, len) UTF-8 byte ranges, without a NUL.
 *   - Output is a sequence of fields separated by a single NUL byte
 *     (no trailing NUL), written into the caller's buffer.
 *   - The return value is the number of bytes written (>= 0) on success,
 *     or a negative status code:
 *       -1 unknown user name    -2 unknown user id
 *       -3 unknown group name   -4 unknown group id
 *       -5 system error         -6 unsupported
 *       -7 output buffer too small
 *
 * Windows account ids are SID strings (for example "S-1-5-21-...-1001").
 * Usernames are formatted as "DOMAIN\name" when a domain is present.
 * The display name comes from GetUserNameExW(NameDisplay) for the
 * current user and falls back to the account name elsewhere.
 *
 * group_ids is exact for the current user (TokenGroups plus the primary
 * group). For any other user there is no portable token to read, so the
 * result is the single primary gid carried by the User record (or
 * Unsupported when that gid is empty).
 */
#ifndef UNICODE
#define UNICODE 1
#endif
#ifndef _UNICODE
#define _UNICODE 1
#endif
#ifndef SECURITY_WIN32
#define SECURITY_WIN32 1
#endif
#include <windows.h>
/* <security.h> (with SECURITY_WIN32) pulls in <sspi.h> then <secext.h> in
 * the right order, defining SEC_ENTRY/BOOLEAN for GetUserNameExW; including
 * <secext.h> directly fails in the SDK headers. */
#include <security.h>
#ifndef ERROR_NONE_MAPPING
#define ERROR_NONE_MAPPING 1332
#endif
#include <limits.h>
#include <sddl.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <userenv.h>

#define BLOOD_OS_USER_UNKNOWN_USER (-1)
#define BLOOD_OS_USER_UNKNOWN_USER_ID (-2)
#define BLOOD_OS_USER_UNKNOWN_GROUP (-3)
#define BLOOD_OS_USER_UNKNOWN_GROUP_ID (-4)
#define BLOOD_OS_USER_SYSTEM_ERROR (-5)
#define BLOOD_OS_USER_UNSUPPORTED (-6)
#define BLOOD_OS_USER_TOO_SMALL (-7)

#define BLOOD_OS_USER_MAX_INPUT 4096
#define BLOOD_OS_USER_SID_BUF 512
/* Worst-case UTF-8 for DOMAIN\name (255+1+256 WCHARs) and NameDisplay
 * can exceed 1024 bytes, so name buffers are sized at 4096. */
#define BLOOD_OS_USER_NAME_BUF 4096
#define BLOOD_OS_USER_PATH_BUF 4096
#define BLOOD_OS_USER_MAX_TOKEN_BYTES 1048576
#define BLOOD_OS_USER_MAX_GROUP_COUNT 65536
#define BLOOD_OS_USER_MAX_ACCOUNT_CHARS 1024
#define BLOOD_OS_USER_MAX_REG_BYTES 32768

static int blood_os_user_input_ok(const unsigned char *s, size_t len) {
    size_t i;
    if (s == NULL) {
        return len == 0;
    }
    if (len > BLOOD_OS_USER_MAX_INPUT) {
        return 0;
    }
    for (i = 0; i < len; i++) {
        if (s[i] == '\0') {
            return 0;
        }
    }
    return 1;
}

static char *blood_os_user_dup_bytes(const unsigned char *s, size_t len) {
    char *copy;
    if (s == NULL && len > 0) {
        return NULL;
    }
    if (len == (size_t)-1) {
        return NULL;
    }
    copy = (char *)malloc(len + 1);
    if (copy == NULL) {
        return NULL;
    }
    if (len > 0) {
        memcpy(copy, s, len);
    }
    copy[len] = '\0';
    return copy;
}

static int blood_os_user_pos_to_status(size_t pos) {
    return pos > (size_t)INT_MAX ? BLOOD_OS_USER_TOO_SMALL : (int)pos;
}

static int blood_os_user_append_field(unsigned char *out, size_t out_len,
                                      size_t *pos, const char *field) {
    size_t len;
    size_t sep;
    if (out == NULL || pos == NULL || field == NULL) {
        return 0;
    }
    len = strlen(field);
    if (*pos > out_len) {
        return 0;
    }
    sep = *pos > 0 ? 1 : 0;
    if (sep > out_len - *pos || len > out_len - *pos - sep) {
        return 0;
    }
    if (sep != 0) {
        out[*pos] = '\0';
        *pos += 1;
    }
    memcpy(out + *pos, field, len);
    *pos += len;
    return 1;
}

/* Convert a UTF-8 byte range to a malloc'd wide string (caller frees). */
static int blood_os_user_utf8_to_wide(const unsigned char *s, size_t len,
                                      wchar_t **out) {
    int needed;
    wchar_t *wide;
    if (!blood_os_user_input_ok(s, len)) {
        return 0;
    }
    if (len > (size_t)INT_MAX) {
        return 0;
    }
    needed = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, (const char *)s,
                                 (int)len, NULL, 0);
    if (needed <= 0 || needed == INT_MAX) {
        return 0;
    }
    wide = (wchar_t *)malloc(sizeof(wchar_t) * (size_t)(needed + 1));
    if (wide == NULL) {
        return 0;
    }
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, (const char *)s,
                            (int)len, wide, needed) <= 0) {
        free(wide);
        return 0;
    }
    wide[needed] = L'\0';
    *out = wide;
    return 1;
}

/* Convert a NUL-terminated wide string to UTF-8 in a fixed buffer. */
static int blood_os_user_wide_to_utf8(const wchar_t *s, char *buf, size_t buf_len) {
    int needed;
    if (s == NULL || buf == NULL || buf_len == 0 || buf_len > (size_t)INT_MAX) {
        return 0;
    }
    needed = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, s, -1, NULL, 0,
                                 NULL, NULL);
    if (needed <= 0 || (size_t)needed > buf_len) {
        return 0;
    }
    if (WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, s, -1, buf,
                            (int)buf_len, NULL, NULL) <= 0) {
        return 0;
    }
    return 1;
}

static int blood_os_user_sid_to_string(PSID sid, char *buf, size_t buf_len) {
    LPWSTR text = NULL;
    int ok;
    if (sid == NULL || !IsValidSid(sid)) {
        return 0;
    }
    if (!ConvertSidToStringSidW(sid, &text)) {
        return 0;
    }
    ok = blood_os_user_wide_to_utf8(text, buf, buf_len);
    LocalFree(text);
    return ok;
}

/* Format an account as "DOMAIN\name" (or just "name").
   Returns 1 on success, 0 when the SID has no account mapping,
   and -1 on a system error. */
static int blood_os_user_format_account(PSID sid, SID_NAME_USE *type_out,
                                        char *buf, size_t buf_len) {
    DWORD name_len = 0;
    DWORD domain_len = 0;
    SID_NAME_USE use = SidTypeUnknown;
    wchar_t *name = NULL;
    wchar_t *domain = NULL;
    wchar_t *combined = NULL;
    DWORD err;
    int result = -1;

    if (sid == NULL || !IsValidSid(sid)) {
        return -1;
    }
    /* Sizing query: NULL buffers with zero counts. name_len comes
     * back in WCHARs, domain_len in WCHARs (not bytes). */
    LookupAccountSidW(NULL, sid, NULL, &name_len, NULL, &domain_len, &use);
    err = GetLastError();
    if (err != ERROR_INSUFFICIENT_BUFFER) {
        return err == ERROR_NONE_MAPPING ? 0 : -1;
    }
    if (name_len > BLOOD_OS_USER_MAX_ACCOUNT_CHARS + 1 ||
        domain_len > BLOOD_OS_USER_MAX_ACCOUNT_CHARS + 1) {
        return -1;
    }
    if (name_len == 0) {
        name_len = 1;
    }
    if (domain_len == 0) {
        domain_len = 1;
    }
    name = (wchar_t *)malloc(sizeof(wchar_t) * (size_t)name_len);
    domain = (wchar_t *)malloc(sizeof(wchar_t) * (size_t)domain_len);
    if (name == NULL || domain == NULL) {
        goto done;
    }
    name[0] = L'\0';
    domain[0] = L'\0';
    if (!LookupAccountSidW(NULL, sid, name, &name_len, domain, &domain_len, &use)) {
        err = GetLastError();
        result = err == ERROR_NONE_MAPPING ? 0 : -1;
        goto done;
    }
    {
        size_t total_chars = (size_t)name_len + (size_t)domain_len + 2;
        if (total_chars > SIZE_MAX / sizeof(wchar_t)) {
            goto done;
        }
        combined = (wchar_t *)malloc(sizeof(wchar_t) * total_chars);
    }
    if (combined == NULL) {
        goto done;
    }
    /* domain_len from the second call excludes the NUL, so test
     * the string itself rather than its length. */
    if (domain[0] != L'\0') {
        size_t domain_chars = wcslen(domain);
        wcscpy(combined, domain);
        combined[domain_chars] = L'\\';
        wcscpy(combined + domain_chars + 1, name);
    } else {
        wcscpy(combined, name);
    }
    if (!blood_os_user_wide_to_utf8(combined, buf, buf_len)) {
        goto done;
    }
    if (type_out != NULL) {
        *type_out = use;
    }
    result = 1;

done:
    free(name);
    free(domain);
    free(combined);
    return result;
}

/* Fetch token information with validated sizing: `needed` is reset to
 * 0 before every sizing call, the call must fail with
 * ERROR_INSUFFICIENT_BUFFER, and the required size must be non-zero and
 * within the 1 MiB token cap. Retries a few times if the token grows
 * between the sizing and fetch calls. On success *info_out is malloc'd
 * (caller frees) and *info_len_out is the byte count returned by the
 * fetch call (the allocated size when the API reports none). */
static int blood_os_user_get_token_info(HANDLE token,
                                        TOKEN_INFORMATION_CLASS info_class,
                                        unsigned char **info_out,
                                        DWORD *info_len_out) {
    int attempt;
    *info_out = NULL;
    *info_len_out = 0;
    for (attempt = 0; attempt < 3; attempt++) {
        DWORD needed = 0;
        DWORD err;
        unsigned char *info;
        DWORD actual = 0;
        GetTokenInformation(token, info_class, NULL, 0, &needed);
        err = GetLastError();
        if (needed == 0 || needed > BLOOD_OS_USER_MAX_TOKEN_BYTES ||
            err != ERROR_INSUFFICIENT_BUFFER) {
            return 0;
        }
        info = (unsigned char *)malloc(needed);
        if (info == NULL) {
            return 0;
        }
        if (GetTokenInformation(token, info_class, info, needed, &actual)) {
            *info_out = info;
            *info_len_out = actual != 0 && actual <= needed ? actual : needed;
            return 1;
        }
        err = GetLastError();
        free(info);
        if (err != ERROR_INSUFFICIENT_BUFFER) {
            return 0;
        }
    }
    return 0;
}

static int blood_os_user_token_sid_string(HANDLE token, TOKEN_INFORMATION_CLASS info_class,
                                          char *buf, size_t buf_len) {
    unsigned char *info = NULL;
    DWORD info_len = 0;
    PSID sid = NULL;
    int ok = 0;

    if (!blood_os_user_get_token_info(token, info_class, &info, &info_len)) {
        return 0;
    }
    if (info_class == TokenUser) {
        if (info_len >= sizeof(TOKEN_USER)) {
            sid = ((TOKEN_USER *)info)->User.Sid;
        }
    } else if (info_class == TokenPrimaryGroup) {
        if (info_len >= sizeof(TOKEN_PRIMARY_GROUP)) {
            sid = ((TOKEN_PRIMARY_GROUP *)info)->PrimaryGroup;
        }
    }
    if (sid != NULL && IsValidSid(sid)) {
        ok = blood_os_user_sid_to_string(sid, buf, buf_len);
    }
    free(info);
    return ok;
}

static int blood_os_user_home_from_token(HANDLE token, char *buf, size_t buf_len) {
    DWORD len = 0;
    wchar_t *wide = NULL;
    int ok = 0;

    GetUserProfileDirectoryW(token, NULL, &len);
    if (len == 0 || len > BLOOD_OS_USER_PATH_BUF) {
        return 0;
    }
    wide = (wchar_t *)malloc(sizeof(wchar_t) * (size_t)len);
    if (wide == NULL) {
        return 0;
    }
    if (GetUserProfileDirectoryW(token, wide, &len)) {
        ok = blood_os_user_wide_to_utf8(wide, buf, buf_len);
    }
    free(wide);
    return ok;
}

/* Best-effort home directory from the ProfileList registry key. */
static int blood_os_user_home_from_registry(const char *uid_str, char *buf, size_t buf_len) {
    static const wchar_t prefix[] =
        L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\ProfileList\\";
    wchar_t *sid_wide = NULL;
    wchar_t *path = NULL;
    wchar_t *raw = NULL;
    wchar_t *expanded = NULL;
    HKEY key = NULL;
    DWORD size = 0;
    DWORD expanded_len = 0;
    int ok = 0;

    if (!blood_os_user_utf8_to_wide((const unsigned char *)uid_str, strlen(uid_str),
                                    &sid_wide)) {
        return 0;
    }
    path = (wchar_t *)malloc(sizeof(wchar_t) * (wcslen(prefix) + wcslen(sid_wide) + 1));
    if (path == NULL) {
        goto done;
    }
    wcscpy(path, prefix);
    wcscat(path, sid_wide);

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, path, 0, KEY_READ, &key) != ERROR_SUCCESS) {
        goto done;
    }
    /* RRF_NOEXPAND is required: RegGetValueW with RRF_RT_REG_EXPAND_SZ
     * alone fails unconditionally with ERROR_INVALID_PARAMETER. The raw
     * value is read unexpanded, size-capped before allocation, then
     * expanded below against the current process environment (so a
     * literal %USERPROFILE% in another user's profile resolves against
     * the current user; ProfileImagePath values are normally literal
     * paths). */
    if (RegGetValueW(key, NULL, L"ProfileImagePath",
                     RRF_RT_REG_EXPAND_SZ | RRF_NOEXPAND, NULL, NULL,
                     &size) != ERROR_SUCCESS ||
        size == 0 || size > BLOOD_OS_USER_MAX_REG_BYTES) {
        goto done;
    }
    raw = (wchar_t *)malloc(size);
    if (raw == NULL) {
        goto done;
    }
    if (RegGetValueW(key, NULL, L"ProfileImagePath",
                     RRF_RT_REG_EXPAND_SZ | RRF_NOEXPAND, NULL, raw,
                     &size) != ERROR_SUCCESS) {
        goto done;
    }
    expanded_len = ExpandEnvironmentStringsW(raw, NULL, 0);
    if (expanded_len == 0 || expanded_len > BLOOD_OS_USER_PATH_BUF) {
        goto done;
    }
    expanded = (wchar_t *)malloc(sizeof(wchar_t) * (size_t)expanded_len);
    if (expanded == NULL) {
        goto done;
    }
    if (ExpandEnvironmentStringsW(raw, expanded, expanded_len) == 0) {
        goto done;
    }
    ok = blood_os_user_wide_to_utf8(expanded, buf, buf_len);

done:
    if (key != NULL) {
        RegCloseKey(key);
    }
    free(sid_wide);
    free(path);
    free(raw);
    free(expanded);
    return ok;
}

static void blood_os_user_copy_trunc(char *dst, size_t dst_len, const char *src) {
    size_t len = strlen(src);
    if (len >= dst_len) {
        len = dst_len - 1;
    }
    memcpy(dst, src, len);
    dst[len] = '\0';
}

/* Build the five-field user record for an account SID. */
static int blood_os_user_write_user_account(unsigned char *out, size_t out_len,
                                            const char *uid_str,
                                            const char *username_str) {
    char gid_buf[BLOOD_OS_USER_SID_BUF];
    char home_buf[BLOOD_OS_USER_PATH_BUF];
    char name_buf[BLOOD_OS_USER_NAME_BUF];
    HANDLE token = NULL;
    size_t pos = 0;

    gid_buf[0] = '\0';
    home_buf[0] = '\0';
    blood_os_user_copy_trunc(name_buf, sizeof(name_buf), username_str);

    if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) {
        char current_uid[BLOOD_OS_USER_SID_BUF];
        if (blood_os_user_token_sid_string(token, TokenUser, current_uid,
                                           sizeof(current_uid)) &&
            strcmp(current_uid, uid_str) == 0) {
            wchar_t display[BLOOD_OS_USER_NAME_BUF];
            char display_buf[BLOOD_OS_USER_NAME_BUF];
            DWORD display_len = (DWORD)(sizeof(display) / sizeof(display[0]));
            blood_os_user_token_sid_string(token, TokenPrimaryGroup, gid_buf,
                                           sizeof(gid_buf));
            blood_os_user_home_from_token(token, home_buf, sizeof(home_buf));
            /* An empty NameDisplay must not overwrite the account-name
             * fallback recorded in name_buf. */
            if (GetUserNameExW(NameDisplay, display, &display_len) &&
                display[0] != L'\0' &&
                blood_os_user_wide_to_utf8(display, display_buf,
                                           sizeof(display_buf)) &&
                display_buf[0] != '\0') {
                blood_os_user_copy_trunc(name_buf, sizeof(name_buf),
                                         display_buf);
            }
        }
        CloseHandle(token);
    }
    if (home_buf[0] == '\0') {
        blood_os_user_home_from_registry(uid_str, home_buf, sizeof(home_buf));
    }

    if (!blood_os_user_append_field(out, out_len, &pos, uid_str)) {
        return BLOOD_OS_USER_TOO_SMALL;
    }
    if (!blood_os_user_append_field(out, out_len, &pos, gid_buf)) {
        return BLOOD_OS_USER_TOO_SMALL;
    }
    if (!blood_os_user_append_field(out, out_len, &pos, username_str)) {
        return BLOOD_OS_USER_TOO_SMALL;
    }
    if (!blood_os_user_append_field(out, out_len, &pos, name_buf)) {
        return BLOOD_OS_USER_TOO_SMALL;
    }
    if (!blood_os_user_append_field(out, out_len, &pos, home_buf)) {
        return BLOOD_OS_USER_TOO_SMALL;
    }
    return blood_os_user_pos_to_status(pos);
}

static int blood_os_user_is_group_type(SID_NAME_USE use) {
    return use == SidTypeGroup || use == SidTypeAlias || use == SidTypeWellKnownGroup;
}

int blood_os_user_current(unsigned char *out, size_t out_len) {
    HANDLE token = NULL;
    unsigned char *info = NULL;
    DWORD info_len = 0;
    PSID sid;
    char uid_buf[BLOOD_OS_USER_SID_BUF];
    char username_buf[BLOOD_OS_USER_NAME_BUF];
    int formatted;
    int rc;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) {
        return BLOOD_OS_USER_SYSTEM_ERROR;
    }
    if (!blood_os_user_get_token_info(token, TokenUser, &info, &info_len) ||
        info_len < sizeof(TOKEN_USER)) {
        free(info);
        CloseHandle(token);
        return BLOOD_OS_USER_SYSTEM_ERROR;
    }
    sid = ((TOKEN_USER *)info)->User.Sid;
    if (sid == NULL || !IsValidSid(sid)) {
        free(info);
        CloseHandle(token);
        return BLOOD_OS_USER_SYSTEM_ERROR;
    }
    if (!blood_os_user_sid_to_string(sid, uid_buf, sizeof(uid_buf))) {
        free(info);
        CloseHandle(token);
        return BLOOD_OS_USER_SYSTEM_ERROR;
    }
    formatted = blood_os_user_format_account(sid, NULL, username_buf,
                                             sizeof(username_buf));
    free(info);
    CloseHandle(token);
    if (formatted == 0) {
        return BLOOD_OS_USER_UNKNOWN_USER;
    }
    if (formatted < 0) {
        return BLOOD_OS_USER_SYSTEM_ERROR;
    }
    rc = blood_os_user_write_user_account(out, out_len, uid_buf, username_buf);
    return rc;
}

/* Shared lookup-by-name path. want_group is 0 for users, 1 for groups. */
static int blood_os_user_lookup_by_name(const unsigned char *name, size_t name_len,
                                        int want_group, unsigned char *out,
                                        size_t out_len) {
    wchar_t *wide = NULL;
    wchar_t *domain = NULL;
    PSID sid = NULL;
    DWORD sid_len = 0;
    DWORD domain_len = 0;
    SID_NAME_USE use = SidTypeUnknown;
    DWORD err;
    char uid_buf[BLOOD_OS_USER_SID_BUF];
    char account_buf[BLOOD_OS_USER_NAME_BUF];
    int formatted;
    int rc = BLOOD_OS_USER_SYSTEM_ERROR;
    int unknown = want_group ? BLOOD_OS_USER_UNKNOWN_GROUP : BLOOD_OS_USER_UNKNOWN_USER;

    if (!blood_os_user_utf8_to_wide(name, name_len, &wide)) {
        return unknown;
    }
    /* Sizing query: NULL buffers with zero counts. cbSid comes back
     * in bytes, cchReferencedDomainName in WCHARs. */
    LookupAccountNameW(NULL, wide, NULL, &sid_len, NULL, &domain_len, &use);
    err = GetLastError();
    if (err != ERROR_INSUFFICIENT_BUFFER) {
        free(wide);
        return err == ERROR_NONE_MAPPING ? unknown : BLOOD_OS_USER_SYSTEM_ERROR;
    }
    if (sid_len == 0) {
        sid_len = 1;
    }
    if (domain_len == 0) {
        domain_len = 1;
    }
    sid = (PSID)malloc(sid_len);
    /* The domain buffer must be real storage: passing NULL with the
     * non-zero count left over from the sizing query makes the API
     * write through NULL (0xc0000005). */
    domain = (wchar_t *)malloc(sizeof(wchar_t) * (size_t)domain_len);
    if (sid == NULL || domain == NULL) {
        free(sid);
        free(domain);
        free(wide);
        return BLOOD_OS_USER_SYSTEM_ERROR;
    }
    if (!LookupAccountNameW(NULL, wide, sid, &sid_len, domain, &domain_len,
                            &use)) {
        err = GetLastError();
        free(sid);
        free(domain);
        free(wide);
        return err == ERROR_NONE_MAPPING ? unknown : BLOOD_OS_USER_SYSTEM_ERROR;
    }
    if (!IsValidSid(sid)) {
        free(sid);
        free(domain);
        free(wide);
        return BLOOD_OS_USER_SYSTEM_ERROR;
    }
    free(domain);
    free(wide);

    if (want_group ? !blood_os_user_is_group_type(use) : use != SidTypeUser) {
        free(sid);
        return unknown;
    }
    if (!blood_os_user_sid_to_string(sid, uid_buf, sizeof(uid_buf))) {
        free(sid);
        return BLOOD_OS_USER_SYSTEM_ERROR;
    }
    formatted = blood_os_user_format_account(sid, NULL, account_buf,
                                             sizeof(account_buf));
    if (formatted == 0) {
        free(sid);
        return unknown;
    }
    if (formatted < 0) {
        free(sid);
        return BLOOD_OS_USER_SYSTEM_ERROR;
    }
    if (want_group) {
        size_t pos = 0;
        if (!blood_os_user_append_field(out, out_len, &pos, uid_buf) ||
            !blood_os_user_append_field(out, out_len, &pos, account_buf)) {
            rc = BLOOD_OS_USER_TOO_SMALL;
        } else {
            rc = blood_os_user_pos_to_status(pos);
        }
    } else {
        rc = blood_os_user_write_user_account(out, out_len, uid_buf, account_buf);
    }
    free(sid);
    return rc;
}

/* Shared lookup-by-SID-string path. want_group is 0 for users, 1 for groups. */
static int blood_os_user_lookup_by_sid(const unsigned char *sid_text, size_t sid_len,
                                       int want_group, unsigned char *out,
                                       size_t out_len) {
    wchar_t *wide = NULL;
    PSID sid = NULL;
    SID_NAME_USE use = SidTypeUnknown;
    char uid_buf[BLOOD_OS_USER_SID_BUF];
    char account_buf[BLOOD_OS_USER_NAME_BUF];
    int formatted;
    int rc = BLOOD_OS_USER_SYSTEM_ERROR;
    int unknown =
        want_group ? BLOOD_OS_USER_UNKNOWN_GROUP_ID : BLOOD_OS_USER_UNKNOWN_USER_ID;

    if (!blood_os_user_utf8_to_wide(sid_text, sid_len, &wide)) {
        return unknown;
    }
    if (!ConvertStringSidToSidW(wide, &sid)) {
        free(wide);
        return unknown;
    }
    free(wide);
    if (sid == NULL || !IsValidSid(sid)) {
        LocalFree(sid);
        return unknown;
    }

    formatted = blood_os_user_format_account(sid, &use, account_buf,
                                             sizeof(account_buf));
    if (formatted == 0) {
        LocalFree(sid);
        return unknown;
    }
    if (formatted < 0) {
        LocalFree(sid);
        return BLOOD_OS_USER_SYSTEM_ERROR;
    }
    if (want_group ? !blood_os_user_is_group_type(use) : use != SidTypeUser) {
        LocalFree(sid);
        return unknown;
    }
    if (!blood_os_user_sid_to_string(sid, uid_buf, sizeof(uid_buf))) {
        LocalFree(sid);
        return BLOOD_OS_USER_SYSTEM_ERROR;
    }
    if (want_group) {
        size_t pos = 0;
        if (!blood_os_user_append_field(out, out_len, &pos, uid_buf) ||
            !blood_os_user_append_field(out, out_len, &pos, account_buf)) {
            rc = BLOOD_OS_USER_TOO_SMALL;
        } else {
            rc = blood_os_user_pos_to_status(pos);
        }
    } else {
        rc = blood_os_user_write_user_account(out, out_len, uid_buf, account_buf);
    }
    LocalFree(sid);
    return rc;
}

int blood_os_user_lookup(const unsigned char *name, size_t name_len,
                         unsigned char *out, size_t out_len) {
    return blood_os_user_lookup_by_name(name, name_len, 0, out, out_len);
}

int blood_os_user_lookup_id(const unsigned char *uid, size_t uid_len,
                            unsigned char *out, size_t out_len) {
    return blood_os_user_lookup_by_sid(uid, uid_len, 0, out, out_len);
}

int blood_os_user_lookup_group(const unsigned char *name, size_t name_len,
                               unsigned char *out, size_t out_len) {
    return blood_os_user_lookup_by_name(name, name_len, 1, out, out_len);
}

int blood_os_user_lookup_group_id(const unsigned char *gid, size_t gid_len,
                                  unsigned char *out, size_t out_len) {
    return blood_os_user_lookup_by_sid(gid, gid_len, 1, out, out_len);
}

/* Strict full-name comparison (DOMAIN\name when the current account is
 * domain-qualified). A bare name must not match a domain-qualified
 * current name here: `alice` and `CORP\alice` are not provably the same
 * account, and treating them as such in group_ids would leak the
 * current user's token groups to a caller naming a different
 * account. Bare-name matching remains available to lookup itself via
 * LookupAccountNameW. */
static int blood_os_user_name_matches(const wchar_t *input, const wchar_t *current) {
    if (input == NULL || current == NULL) {
        return 0;
    }
    return _wcsicmp(input, current) == 0;
}

int blood_os_user_group_ids(const unsigned char *username, size_t username_len,
                            const unsigned char *uid, size_t uid_len,
                            const unsigned char *gid, size_t gid_len,
                            unsigned char *out, size_t out_len) {
    char *username_copy;
    char *uid_copy;
    char *gid_copy;
    HANDLE token = NULL;
    char current_uid[BLOOD_OS_USER_SID_BUF];
    char current_name[BLOOD_OS_USER_NAME_BUF];
    char primary_gid[BLOOD_OS_USER_SID_BUF];
    int is_current = 0;
    unsigned char *info = NULL;
    DWORD info_len = 0;
    char **list = NULL;
    DWORD list_count = 0;
    size_t pos = 0;
    int rc = 0;
    DWORD i;

    if (!blood_os_user_input_ok(username, username_len) ||
        !blood_os_user_input_ok(uid, uid_len) ||
        !blood_os_user_input_ok(gid, gid_len)) {
        return BLOOD_OS_USER_SYSTEM_ERROR;
    }
    username_copy = blood_os_user_dup_bytes(username, username_len);
    uid_copy = blood_os_user_dup_bytes(uid, uid_len);
    gid_copy = blood_os_user_dup_bytes(gid, gid_len);
    if (username_copy == NULL || uid_copy == NULL || gid_copy == NULL) {
        free(username_copy);
        free(uid_copy);
        free(gid_copy);
        return BLOOD_OS_USER_SYSTEM_ERROR;
    }

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) {
        free(username_copy);
        free(uid_copy);
        free(gid_copy);
        return BLOOD_OS_USER_SYSTEM_ERROR;
    }
    /* Read the token user once (validated sizing) and derive both the
     * current uid string and, when needed, the formatted current name
     * from its SID. TokenPrimaryGroup is deliberately not queried until
     * the caller is known to be the current user. */
    if (!blood_os_user_get_token_info(token, TokenUser, &info, &info_len) ||
        info_len < sizeof(TOKEN_USER)) {
        free(info);
        CloseHandle(token);
        free(username_copy);
        free(uid_copy);
        free(gid_copy);
        return BLOOD_OS_USER_SYSTEM_ERROR;
    }
    {
        PSID current_sid = ((TOKEN_USER *)info)->User.Sid;
        if (current_sid == NULL || !IsValidSid(current_sid) ||
            !blood_os_user_sid_to_string(current_sid, current_uid,
                                         sizeof(current_uid))) {
            free(info);
            CloseHandle(token);
            free(username_copy);
            free(uid_copy);
            free(gid_copy);
            return BLOOD_OS_USER_SYSTEM_ERROR;
        }
        /* Identity decision: an explicitly supplied uid is authoritative
         * and must match exactly — a bare or full username match can
         * never promote a different uid to the current user (that would
         * return the current user's privileged token groups for another
         * account). Only with no uid at all do we fall back to a strict
         * full formatted-name comparison. */
        if (uid_len > 0) {
            is_current = strcmp(uid_copy, current_uid) == 0;
        } else if (blood_os_user_format_account(current_sid, NULL, current_name,
                                                sizeof(current_name)) == 1) {
            wchar_t *input_wide = NULL;
            wchar_t *current_wide = NULL;
            if (blood_os_user_utf8_to_wide(username, username_len, &input_wide) &&
                blood_os_user_utf8_to_wide((const unsigned char *)current_name,
                                           strlen(current_name),
                                           &current_wide) &&
                blood_os_user_name_matches(input_wide, current_wide)) {
                is_current = 1;
            }
            free(input_wide);
            free(current_wide);
        }
    }
    free(info);
    info = NULL;
    info_len = 0;
    if (is_current &&
        !blood_os_user_token_sid_string(token, TokenPrimaryGroup, primary_gid,
                                        sizeof(primary_gid))) {
        CloseHandle(token);
        free(username_copy);
        free(uid_copy);
        free(gid_copy);
        return BLOOD_OS_USER_SYSTEM_ERROR;
    }

    if (!is_current) {
        CloseHandle(token);
        if (gid_copy[0] != '\0') {
            if (!blood_os_user_append_field(out, out_len, &pos, gid_copy)) {
                rc = BLOOD_OS_USER_TOO_SMALL;
            } else {
                rc = blood_os_user_pos_to_status(pos);
            }
        } else {
            rc = BLOOD_OS_USER_UNSUPPORTED;
        }
        free(username_copy);
        free(uid_copy);
        free(gid_copy);
        return rc;
    }

    if (!blood_os_user_get_token_info(token, TokenGroups, &info, &info_len)) {
        free(info);
        CloseHandle(token);
        free(username_copy);
        free(uid_copy);
        free(gid_copy);
        return BLOOD_OS_USER_SYSTEM_ERROR;
    }
    CloseHandle(token);
    free(username_copy);
    free(uid_copy);
    free(gid_copy);

    {
        TOKEN_GROUPS *groups = (TOKEN_GROUPS *)info;
        DWORD capacity;
        /* Bounds validation before trusting GroupCount: header must fit,
         * count is capped, and the Groups slice must lie within the
         * fetched byte count (no DWORD wrap, no over-read). */
        if (info_len < (DWORD)sizeof(DWORD) ||
            info_len < (DWORD)offsetof(TOKEN_GROUPS, Groups) ||
            groups->GroupCount > BLOOD_OS_USER_MAX_GROUP_COUNT ||
            (size_t)groups->GroupCount >
                ((size_t)info_len - offsetof(TOKEN_GROUPS, Groups)) /
                    sizeof(SID_AND_ATTRIBUTES)) {
            free(info);
            return BLOOD_OS_USER_SYSTEM_ERROR;
        }
        capacity = groups->GroupCount + 1;
        if ((size_t)capacity > SIZE_MAX / sizeof(char *)) {
            free(info);
            return BLOOD_OS_USER_SYSTEM_ERROR;
        }
        list = (char **)malloc(sizeof(char *) * (size_t)capacity);
        if (list == NULL) {
            free(info);
            return BLOOD_OS_USER_SYSTEM_ERROR;
        }
        /* The primary group first; token groups follow without repeats. */
        list[list_count] = blood_os_user_dup_bytes(
            (const unsigned char *)primary_gid, strlen(primary_gid));
        if (list[list_count] == NULL) {
            free(list);
            free(info);
            return BLOOD_OS_USER_SYSTEM_ERROR;
        }
        list_count++;
        for (i = 0; i < groups->GroupCount; i++) {
            char sid_buf[BLOOD_OS_USER_SID_BUF];
            DWORD j;
            int duplicate = 0;
            if (groups->Groups[i].Sid == NULL ||
                !IsValidSid(groups->Groups[i].Sid) ||
                !blood_os_user_sid_to_string(groups->Groups[i].Sid, sid_buf,
                                             sizeof(sid_buf))) {
                rc = BLOOD_OS_USER_SYSTEM_ERROR;
                goto write_list;
            }
            for (j = 0; j < list_count; j++) {
                if (strcmp(list[j], sid_buf) == 0) {
                    duplicate = 1;
                    break;
                }
            }
            if (duplicate) {
                continue;
            }
            list[list_count] = blood_os_user_dup_bytes(
                (const unsigned char *)sid_buf, strlen(sid_buf));
            if (list[list_count] == NULL) {
                rc = BLOOD_OS_USER_SYSTEM_ERROR;
                goto write_list;
            }
            list_count++;
        }
    }

write_list:
    if (rc == BLOOD_OS_USER_SYSTEM_ERROR) {
        /* fall through to cleanup with the error status */
    } else {
        for (i = 0; i < list_count; i++) {
            if (!blood_os_user_append_field(out, out_len, &pos, list[i])) {
                rc = BLOOD_OS_USER_TOO_SMALL;
                break;
            }
        }
        if (rc != BLOOD_OS_USER_TOO_SMALL) {
            rc = blood_os_user_pos_to_status(pos);
        }
    }
    for (i = 0; i < list_count; i++) {
        free(list[i]);
    }
    free(list);
    free(info);
    return rc;
}
