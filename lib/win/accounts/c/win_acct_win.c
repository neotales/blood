/* win_acct: Windows local accounts (netapi32) backend.
 *
 * Blood passes UTF-8 byte slices; this shim converts to UTF-16 (`W`
 * APIs via lm.h) and packs results back into a caller-owned buffer:
 *
 *   list_users:   u32 total | u32 count |
 *                 per user: field(name) field(full_name) field(comment)
 *                            u32 disabled
 *   list_groups:  u32 total | u32 count |
 *                 per group: field(name) field(comment)
 *   list_group_members:
 *                 u32 total | u32 count | field(name)...
 *
 * where field(x) is `u32 len | len raw UTF-8 bytes`. All integers are
 * little-endian. If the output buffer is too small the shim returns
 * status 7 and stores the required total length in the first four
 * bytes, so Blood can retry with a right-sized buffer.
 *
 * Status codes: 0 ok, 1 unsupported, 2 already exists, 3 not found,
 * 4 access denied, 5 invalid name, 6 password policy violation,
 * 7 buffer too small, negative = -(Win32/NetApi error code) for
 * AccountError.SystemError.
 *
 * No password byte is ever copied into a diagnostic; error paths return
 * only the numeric status, and the wide password copy is wiped before
 * it is freed.
 */
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0600
#endif
#include <windows.h>
#include <lm.h>

#include <limits.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define ST_OK 0
#define ST_UNSUPPORTED 1
#define ST_ALREADY_EXISTS 2
#define ST_NOT_FOUND 3
#define ST_ACCESS_DENIED 4
#define ST_INVALID_NAME 5
#define ST_PASSWORD_POLICY 6
#define ST_BUFFER_TOO_SMALL 7

/* NetApi / Win32 error codes (lm.h / winerror.h normally provide
 * these; keep numeric fallbacks so the shim builds even with a
 * trimmed SDK header). Values verified against MinGW lmerr.h /
 * winerror.h: NERR_PasswordTooShort is 2245 (NERR_BASE+145; 2225 is
 * NERR_ResourceExists), ERROR_NO_SUCH_MEMBER is 1387 (1388 is
 * ERROR_INVALID_MEMBER), and there is no NERR_NoSuchMember (2228 is
 * NERR_ACFNoRoom, so it must never map to ST_NOT_FOUND). */
#ifndef NERR_UserExists
#define NERR_UserExists 2224
#endif
#ifndef NERR_GroupExists
#define NERR_GroupExists 2223
#endif
#ifndef NERR_UserNotFound
#define NERR_UserNotFound 2221
#endif
#ifndef NERR_GroupNotFound
#define NERR_GroupNotFound 2220
#endif
#ifndef NERR_BadPassword
#define NERR_BadPassword 2203
#endif
#ifndef NERR_PasswordCantChange
#define NERR_PasswordCantChange 2243
#endif
#ifndef NERR_PasswordTooShort
#define NERR_PasswordTooShort 2245
#endif
#ifndef NERR_PasswordTooRecent
#define NERR_PasswordTooRecent 2246
#endif
#ifndef NERR_PasswordTooLong
#define NERR_PasswordTooLong 2703
#endif
#ifndef NERR_PasswordNotComplexEnough
#define NERR_PasswordNotComplexEnough 2704
#endif
#ifndef NERR_PasswordFilterError
#define NERR_PasswordFilterError 2705
#endif
#ifndef ERROR_USER_EXISTS
#define ERROR_USER_EXISTS 1316L
#endif
#ifndef ERROR_NO_SUCH_USER
#define ERROR_NO_SUCH_USER 1317L
#endif
#ifndef ERROR_INVALID_ACCOUNT_NAME
#define ERROR_INVALID_ACCOUNT_NAME 1315L
#endif
#ifndef ERROR_PASSWORD_RESTRICTION
#define ERROR_PASSWORD_RESTRICTION 1325L
#endif
#ifndef ERROR_NONE_MAPPED
#define ERROR_NONE_MAPPED 1332L
#endif
#ifndef ERROR_NO_SUCH_ALIAS
#define ERROR_NO_SUCH_ALIAS 1376L
#endif
#ifndef ERROR_MEMBER_NOT_IN_ALIAS
#define ERROR_MEMBER_NOT_IN_ALIAS 1377L
#endif
#ifndef ERROR_MEMBER_IN_ALIAS
#define ERROR_MEMBER_IN_ALIAS 1378L
#endif
#ifndef ERROR_ALIAS_EXISTS
#define ERROR_ALIAS_EXISTS 1379L
#endif
#ifndef ERROR_NO_SUCH_MEMBER
#define ERROR_NO_SUCH_MEMBER 1387L
#endif
#ifndef ERROR_INVALID_MEMBER
#define ERROR_INVALID_MEMBER 1388L
#endif
#ifndef ERROR_PRIVILEGE_NOT_HELD
#define ERROR_PRIVILEGE_NOT_HELD 1314L
#endif
#ifndef WC_ERR_INVALID_CHARS
#define WC_ERR_INVALID_CHARS 0x00000080
#endif

/* Bounds for the Net*Enum pagination loops below: a misbehaving or
 * racing server that keeps answering ERROR_MORE_DATA must not hang
 * the caller forever. */
#define MAX_ENUM_ITERATIONS 1024
#define MAX_ENUM_ENTRIES 65536u

static int32_t map_error(DWORD err) {
    switch (err) {
    case (DWORD)NERR_UserExists:
    case (DWORD)NERR_GroupExists:
    case (DWORD)ERROR_USER_EXISTS:
    case (DWORD)ERROR_ALIAS_EXISTS:
    case (DWORD)ERROR_MEMBER_IN_ALIAS:
    case ERROR_ALREADY_EXISTS:
        return ST_ALREADY_EXISTS;
    case (DWORD)NERR_UserNotFound:
    case (DWORD)NERR_GroupNotFound:
    case (DWORD)ERROR_NO_SUCH_MEMBER:
    case (DWORD)ERROR_NO_SUCH_ALIAS:
    case (DWORD)ERROR_MEMBER_NOT_IN_ALIAS:
    case (DWORD)ERROR_NO_SUCH_USER:
    case (DWORD)ERROR_NONE_MAPPED:
    case ERROR_FILE_NOT_FOUND:
        return ST_NOT_FOUND;
    case ERROR_ACCESS_DENIED:
    case (DWORD)ERROR_PRIVILEGE_NOT_HELD:
        return ST_ACCESS_DENIED;
    case ERROR_INVALID_PARAMETER:
    case ERROR_BAD_ARGUMENTS:
    case (DWORD)ERROR_INVALID_ACCOUNT_NAME:
    case (DWORD)ERROR_INVALID_MEMBER:
        return ST_INVALID_NAME;
    case (DWORD)NERR_PasswordTooShort:
    case (DWORD)NERR_BadPassword:
    case (DWORD)NERR_PasswordTooLong:
    case (DWORD)NERR_PasswordNotComplexEnough:
    case (DWORD)NERR_PasswordFilterError:
    case (DWORD)NERR_PasswordCantChange:
    case (DWORD)NERR_PasswordTooRecent:
    case (DWORD)ERROR_PASSWORD_RESTRICTION:
        return ST_PASSWORD_POLICY;
    case ERROR_NOT_SUPPORTED:
        return ST_UNSUPPORTED;
    default:
        /* Codes above INT32_MAX would flip sign under negation
         * (0xFFFFFFFF would read as +1, colliding with sentinels,
         * and 0x80000000 has no positive i32 magnitude). Clamp the
         * magnitude to INT32_MAX so Blood's negation is safe. */
        if (err > (DWORD)INT32_MAX) {
            return -INT32_MAX;
        }
        return -(int32_t)err;
    }
}

/* UTF-8 -> heap UTF-16 (NUL-terminated). Returns NULL on invalid
 * input (NULL bytes with len > 0, len > INT_MAX, malformed UTF-8, or
 * OOM). On success `*out_bytes` (when non-NULL) receives the full
 * allocated byte count including the terminator, so secret callers
 * can SecureZeroMemory the whole buffer before freeing; on failure
 * after allocation the buffer is zeroed over its full length before
 * it is freed. */
static wchar_t *utf8_to_wide_ex(const uint8_t *bytes, size_t len,
                                size_t *out_bytes) {
    int wide_len;
    wchar_t *wide;
    size_t alloc_bytes;
    if (out_bytes != NULL) {
        *out_bytes = 0;
    }
    if (len > (size_t)INT_MAX || (len > 0 && bytes == NULL)) {
        return NULL;
    }
    if (len == 0) {
        wide = (wchar_t *)malloc(sizeof(wchar_t));
        if (wide != NULL) {
            wide[0] = L'\0';
            if (out_bytes != NULL) {
                *out_bytes = sizeof(wchar_t);
            }
        }
        return wide;
    }
    wide_len = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
                                   (const char *)bytes, (int)len, NULL, 0);
    if (wide_len <= 0) {
        return NULL;
    }
    if ((size_t)wide_len + 1 > SIZE_MAX / sizeof(wchar_t)) {
        return NULL;
    }
    alloc_bytes = ((size_t)wide_len + 1) * sizeof(wchar_t);
    wide = (wchar_t *)malloc(alloc_bytes);
    if (wide == NULL) {
        return NULL;
    }
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
                            (const char *)bytes, (int)len, wide,
                            wide_len) <= 0) {
        SecureZeroMemory(wide, alloc_bytes);
        free(wide);
        return NULL;
    }
    wide[wide_len] = L'\0';
    if (out_bytes != NULL) {
        *out_bytes = alloc_bytes;
    }
    return wide;
}

static wchar_t *utf8_to_wide(const uint8_t *bytes, size_t len) {
    return utf8_to_wide_ex(bytes, len, NULL);
}

static int has_nul(const uint8_t *bytes, size_t len) {
    size_t i;
    if (bytes == NULL) {
        return len > 0;
    }
    for (i = 0; i < len; i++) {
        if (bytes[i] == 0) {
            return 1;
        }
    }
    return 0;
}

static int bad_name_arg(const uint8_t *bytes, size_t len) {
    if (len == 0 || len > (size_t)INT_MAX) {
        return 1;
    }
    if (bytes == NULL) {
        return 1;
    }
    return has_nul(bytes, len);
}

/* An optional text argument (password, full name, comment): empty is
 * fine (NULL tolerated), but a non-empty NULL pointer, an over-long
 * length, or an embedded NUL is invalid. */
static int bad_opt_arg(const uint8_t *bytes, size_t len) {
    if (len > (size_t)INT_MAX) {
        return 1;
    }
    if (len == 0) {
        return 0;
    }
    if (bytes == NULL) {
        return 1;
    }
    return has_nul(bytes, len);
}

/* --- output packing ---------------------------------------------------- */

typedef struct {
    uint8_t *buf;
    size_t cap;
    size_t pos;
    int overflow;
    int failed;
} writer_t;

static void wr_init(writer_t *w, uint8_t *buf, size_t cap) {
    w->buf = buf;
    w->cap = cap;
    w->pos = 0;
    w->overflow = 0;
    w->failed = 0;
}

static size_t wr_saturating_add(size_t a, size_t b) {
    if (b > SIZE_MAX - a) {
        return SIZE_MAX;
    }
    return a + b;
}

/* Reserves `len` bytes: returns 1 when they fit in the buffer at the
 * current position. Bounds are compared in subtraction form
 * (`len > cap - pos`, only once `pos <= cap` is known) so `pos + len`
 * can never wrap size_t and bypass the check. On overflow the
 * position still advances (saturating) so `finish_pack` can report
 * the required size; on failure it advances the same way. */
static int wr_reserve(writer_t *w, size_t len) {
    if (w->failed || w->overflow) {
        w->pos = wr_saturating_add(w->pos, len);
        return 0;
    }
    if (w->buf == NULL || w->pos > w->cap || len > w->cap - w->pos) {
        w->overflow = 1;
        w->pos = wr_saturating_add(w->pos, len);
        return 0;
    }
    return 1;
}

static void wr_u32(writer_t *w, uint32_t value) {
    if (!wr_reserve(w, 4)) {
        return;
    }
    w->buf[w->pos] = (uint8_t)(value & 0xffu);
    w->buf[w->pos + 1] = (uint8_t)((value >> 8) & 0xffu);
    w->buf[w->pos + 2] = (uint8_t)((value >> 16) & 0xffu);
    w->buf[w->pos + 3] = (uint8_t)((value >> 24) & 0xffu);
    w->pos += 4;
}

static void wr_bytes(writer_t *w, const void *data, size_t len) {
    if (len > 0 && data == NULL) {
        w->failed = 1;
        w->pos = wr_saturating_add(w->pos, len);
        return;
    }
    if (!wr_reserve(w, len)) {
        return;
    }
    if (len > 0) {
        memcpy(w->buf + w->pos, data, len);
    }
    w->pos += len;
}

static void wr_field_bytes(writer_t *w, const void *data, size_t len) {
    if (len > (size_t)UINT32_MAX) {
        w->failed = 1;
        w->pos = wr_saturating_add(w->pos, wr_saturating_add(4, len));
        return;
    }
    wr_u32(w, (uint32_t)len);
    wr_bytes(w, data, len);
}

/* Wide string -> UTF-8 bytes appended as a length-prefixed field.
 * Conversion uses WC_ERR_INVALID_CHARS so unpaired surrogates fail
 * instead of silently becoming U+FFFD; any conversion or allocation
 * failure sets `w->failed` (the caller then fails the whole call)
 * rather than silently writing an empty field. A NULL wide string
 * (an unset API field) still packs as an empty field. */
static void wr_field_wide(writer_t *w, const wchar_t *text) {
    int needed;
    char *tmp;
    if (text == NULL) {
        wr_field_bytes(w, "", 0);
        return;
    }
    needed = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text, -1,
                                 NULL, 0, NULL, NULL);
    if (needed <= 0) {
        w->failed = 1;
        return;
    }
    tmp = (char *)malloc((size_t)needed);
    if (tmp == NULL) {
        w->failed = 1;
        return;
    }
    if (WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text, -1, tmp,
                            needed, NULL, NULL) <= 0) {
        free(tmp);
        w->failed = 1;
        return;
    }
    /* `needed` includes the NUL terminator; drop it. */
    wr_field_bytes(w, tmp, (size_t)needed - 1);
    free(tmp);
}

static void wr_store_u32(uint8_t *buf, uint32_t value) {
    buf[0] = (uint8_t)(value & 0xffu);
    buf[1] = (uint8_t)((value >> 8) & 0xffu);
    buf[2] = (uint8_t)((value >> 16) & 0xffu);
    buf[3] = (uint8_t)((value >> 24) & 0xffu);
}

static int32_t finish_pack(writer_t *w) {
    if (w->failed) {
        return -(int32_t)ERROR_INVALID_DATA;
    }
    if (w->overflow || w->pos > (size_t)UINT32_MAX) {
        if (w->buf != NULL && w->cap >= 4) {
            /* Clamp: a required size above UINT32_MAX cannot be
             * represented; Blood rejects anything over its own cap. */
            uint32_t need = w->pos > (size_t)UINT32_MAX
                                ? UINT32_MAX
                                : (uint32_t)w->pos;
            wr_store_u32(w->buf, need);
        }
        return ST_BUFFER_TOO_SMALL;
    }
    if (w->buf == NULL || w->cap < 4) {
        return ST_BUFFER_TOO_SMALL;
    }
    wr_store_u32(w->buf, (uint32_t)w->pos);
    return ST_OK;
}

/* Bump the count placeholder at offset 4 (only when not overflowing). */
static void wr_bump_count(writer_t *w) {
    uint32_t count;
    if (w->overflow || w->failed || w->buf == NULL || w->cap < 8) {
        return;
    }
    count = (uint32_t)w->buf[4] | ((uint32_t)w->buf[5] << 8) |
            ((uint32_t)w->buf[6] << 16) | ((uint32_t)w->buf[7] << 24);
    if (count == UINT32_MAX) {
        w->failed = 1;
        return;
    }
    count += 1;
    wr_store_u32(w->buf + 4, count);
}

/* --- entry points ------------------------------------------------------ */

int32_t blood_win_acct_available(void) {
    /* NetUserEnum with level 0 proves netapi32 is callable here. A
     * small preferred-max-length bound keeps the probe cheap: it
     * allocates at most one small page instead of every local user
     * on the host (MAX_PREFERRED_LENGTH). */
    LPBYTE buf = NULL;
    DWORD entries_read = 0;
    DWORD total_entries = 0;
    DWORD resume = 0;
    DWORD rc = NetUserEnum(NULL, 0, FILTER_NORMAL_ACCOUNT, &buf,
                           256, &entries_read, &total_entries,
                           &resume);
    if (buf != NULL) {
        NetApiBufferFree(buf);
    }
    if (rc == NERR_Success || rc == ERROR_MORE_DATA) {
        return 1;
    }
    return 0;
}

int32_t blood_win_acct_list_users(uint8_t *out, size_t out_cap) {
    writer_t w;
    DWORD resume = 0;
    size_t entries_seen = 0;
    int iteration;
    int done = 0;
    if (out == NULL && out_cap > 0) {
        return ST_INVALID_NAME;
    }
    wr_init(&w, out, out_cap);
    wr_u32(&w, 0);
    wr_u32(&w, 0);
    for (iteration = 0; iteration < MAX_ENUM_ITERATIONS; iteration++) {
        LPBYTE raw = NULL;
        USER_INFO_2 *users = NULL;
        DWORD entries_read = 0;
        DWORD total_entries = 0;
        DWORD rc = NetUserEnum(NULL, 2, FILTER_NORMAL_ACCOUNT, &raw,
                               (DWORD)-1, &entries_read, &total_entries,
                               &resume);
        DWORD i;
        if (rc != NERR_Success && rc != ERROR_MORE_DATA) {
            if (raw != NULL) {
                NetApiBufferFree(raw);
            }
            return map_error(rc);
        }
        if (raw == NULL && entries_read > 0) {
            return -(int32_t)ERROR_INVALID_DATA;
        }
        if ((size_t)entries_read > (size_t)MAX_ENUM_ENTRIES - entries_seen) {
            if (raw != NULL) {
                NetApiBufferFree(raw);
            }
            return -(int32_t)ERROR_INVALID_DATA;
        }
        entries_seen += (size_t)entries_read;
        users = (USER_INFO_2 *)raw;
        for (i = 0; i < entries_read; i++) {
            wr_field_wide(&w, users[i].usri2_name);
            wr_field_wide(&w, users[i].usri2_full_name);
            wr_field_wide(&w, users[i].usri2_comment);
            wr_u32(&w, (users[i].usri2_flags & UF_ACCOUNTDISABLE) != 0 ? 1u : 0u);
            wr_bump_count(&w);
            if (w.failed) {
                break;
            }
        }
        if (raw != NULL) {
            NetApiBufferFree(raw);
        }
        if (w.failed) {
            return finish_pack(&w);
        }
        if (rc != ERROR_MORE_DATA) {
            done = 1;
            break;
        }
    }
    if (!done) {
        return -(int32_t)ERROR_MORE_DATA;
    }
    return finish_pack(&w);
}

int32_t blood_win_acct_create_user(const uint8_t *name, size_t name_len,
                                   const uint8_t *password,
                                   size_t password_len,
                                   const uint8_t *full_name,
                                   size_t full_name_len,
                                   const uint8_t *comment,
                                   size_t comment_len, int32_t disabled) {
    wchar_t *wname = NULL;
    wchar_t *wpassword = NULL;
    wchar_t *wfull = NULL;
    wchar_t *wcomment = NULL;
    size_t wpassword_bytes = 0;
    USER_INFO_2 info;
    DWORD parm_err = 0;
    DWORD rc;
    int32_t status = ST_OK;

    if (bad_name_arg(name, name_len) || bad_opt_arg(password, password_len) ||
        bad_opt_arg(full_name, full_name_len) ||
        bad_opt_arg(comment, comment_len)) {
        return ST_INVALID_NAME;
    }
    wname = utf8_to_wide(name, name_len);
    wcomment = utf8_to_wide(comment, comment_len);
    wfull = utf8_to_wide(full_name, full_name_len);
    wpassword = password_len > 0
                    ? utf8_to_wide_ex(password, password_len,
                                      &wpassword_bytes)
                    : NULL;
    if (wname == NULL || wcomment == NULL || wfull == NULL ||
        (password_len > 0 && wpassword == NULL)) {
        free(wname);
        free(wcomment);
        free(wfull);
        if (wpassword != NULL) {
            SecureZeroMemory(wpassword, wpassword_bytes);
            free(wpassword);
        }
        return ST_INVALID_NAME;
    }

    memset(&info, 0, sizeof(info));
    info.usri2_name = wname;
    info.usri2_password = wpassword;
    info.usri2_priv = USER_PRIV_USER;
    info.usri2_home_dir = L"";
    info.usri2_comment = wcomment;
    info.usri2_flags = UF_SCRIPT | UF_NORMAL_ACCOUNT |
                       (disabled != 0 ? UF_ACCOUNTDISABLE : 0u);
    info.usri2_script_path = L"";
    info.usri2_full_name = wfull;
    info.usri2_usr_comment = L"";
    info.usri2_parms = L"";
    info.usri2_workstations = L"";
    info.usri2_acct_expires = (DWORD)-1;
    info.usri2_max_storage = (DWORD)-1;
    info.usri2_units_per_week = UNITS_PER_WEEK;

    (void)parm_err;
    rc = NetUserAdd(NULL, 2, (LPBYTE)&info, &parm_err);
    if (rc != NERR_Success) {
        status = map_error(rc);
    }
    if (wpassword != NULL) {
        SecureZeroMemory(wpassword, wpassword_bytes);
    }
    free(wname);
    free(wpassword);
    free(wfull);
    free(wcomment);
    return status;
}

int32_t blood_win_acct_delete_user(const uint8_t *name, size_t name_len) {
    wchar_t *wname;
    DWORD rc;
    if (bad_name_arg(name, name_len)) {
        return ST_INVALID_NAME;
    }
    wname = utf8_to_wide(name, name_len);
    if (wname == NULL) {
        return ST_INVALID_NAME;
    }
    rc = NetUserDel(NULL, wname);
    free(wname);
    if (rc != NERR_Success) {
        return map_error(rc);
    }
    return ST_OK;
}

int32_t blood_win_acct_list_groups(uint8_t *out, size_t out_cap) {
    writer_t w;
    DWORD_PTR resume = 0;
    size_t entries_seen = 0;
    int iteration;
    int done = 0;
    if (out == NULL && out_cap > 0) {
        return ST_INVALID_NAME;
    }
    wr_init(&w, out, out_cap);
    wr_u32(&w, 0);
    wr_u32(&w, 0);
    for (iteration = 0; iteration < MAX_ENUM_ITERATIONS; iteration++) {
        LPBYTE raw = NULL;
        LOCALGROUP_INFO_1 *groups = NULL;
        DWORD entries_read = 0;
        DWORD total_entries = 0;
        DWORD rc = NetLocalGroupEnum(NULL, 1, &raw, (DWORD)-1,
                                     &entries_read, &total_entries,
                                     &resume);
        DWORD i;
        if (rc != NERR_Success && rc != ERROR_MORE_DATA) {
            if (raw != NULL) {
                NetApiBufferFree(raw);
            }
            return map_error(rc);
        }
        if (raw == NULL && entries_read > 0) {
            return -(int32_t)ERROR_INVALID_DATA;
        }
        if ((size_t)entries_read > (size_t)MAX_ENUM_ENTRIES - entries_seen) {
            if (raw != NULL) {
                NetApiBufferFree(raw);
            }
            return -(int32_t)ERROR_INVALID_DATA;
        }
        entries_seen += (size_t)entries_read;
        groups = (LOCALGROUP_INFO_1 *)raw;
        for (i = 0; i < entries_read; i++) {
            wr_field_wide(&w, groups[i].lgrpi1_name);
            wr_field_wide(&w, groups[i].lgrpi1_comment);
            wr_bump_count(&w);
            if (w.failed) {
                break;
            }
        }
        if (raw != NULL) {
            NetApiBufferFree(raw);
        }
        if (w.failed) {
            return finish_pack(&w);
        }
        if (rc != ERROR_MORE_DATA) {
            done = 1;
            break;
        }
    }
    if (!done) {
        return -(int32_t)ERROR_MORE_DATA;
    }
    return finish_pack(&w);
}

int32_t blood_win_acct_create_group(const uint8_t *name, size_t name_len,
                                    const uint8_t *comment,
                                    size_t comment_len) {
    wchar_t *wname;
    wchar_t *wcomment;
    LOCALGROUP_INFO_1 info;
    DWORD parm_err = 0;
    DWORD rc;
    if (bad_name_arg(name, name_len) || bad_opt_arg(comment, comment_len)) {
        return ST_INVALID_NAME;
    }
    wname = utf8_to_wide(name, name_len);
    wcomment = utf8_to_wide(comment, comment_len);
    if (wname == NULL || wcomment == NULL) {
        free(wname);
        free(wcomment);
        return ST_INVALID_NAME;
    }
    memset(&info, 0, sizeof(info));
    info.lgrpi1_name = wname;
    info.lgrpi1_comment = wcomment;
    rc = NetLocalGroupAdd(NULL, 1, (LPBYTE)&info, &parm_err);
    free(wname);
    free(wcomment);
    if (rc != NERR_Success) {
        return map_error(rc);
    }
    return ST_OK;
}

int32_t blood_win_acct_delete_group(const uint8_t *name, size_t name_len) {
    wchar_t *wname;
    DWORD rc;
    if (bad_name_arg(name, name_len)) {
        return ST_INVALID_NAME;
    }
    wname = utf8_to_wide(name, name_len);
    if (wname == NULL) {
        return ST_INVALID_NAME;
    }
    rc = NetLocalGroupDel(NULL, wname);
    free(wname);
    if (rc != NERR_Success) {
        return map_error(rc);
    }
    return ST_OK;
}

int32_t blood_win_acct_add_group_member(const uint8_t *group,
                                        size_t group_len,
                                        const uint8_t *member,
                                        size_t member_len) {
    wchar_t *wgroup;
    wchar_t *wmember;
    LOCALGROUP_MEMBERS_INFO_3 member_info;
    DWORD rc;
    if (bad_name_arg(group, group_len) || bad_name_arg(member, member_len)) {
        return ST_INVALID_NAME;
    }
    wgroup = utf8_to_wide(group, group_len);
    wmember = utf8_to_wide(member, member_len);
    if (wgroup == NULL || wmember == NULL) {
        free(wgroup);
        free(wmember);
        return ST_INVALID_NAME;
    }
    member_info.lgrmi3_domainandname = wmember;
    rc = NetLocalGroupAddMembers(NULL, wgroup, 3, (LPBYTE)&member_info, 1);
    free(wgroup);
    free(wmember);
    if (rc != NERR_Success) {
        return map_error(rc);
    }
    return ST_OK;
}

int32_t blood_win_acct_remove_group_member(const uint8_t *group,
                                           size_t group_len,
                                           const uint8_t *member,
                                           size_t member_len) {
    wchar_t *wgroup;
    wchar_t *wmember;
    LOCALGROUP_MEMBERS_INFO_3 member_info;
    DWORD rc;
    if (bad_name_arg(group, group_len) || bad_name_arg(member, member_len)) {
        return ST_INVALID_NAME;
    }
    wgroup = utf8_to_wide(group, group_len);
    wmember = utf8_to_wide(member, member_len);
    if (wgroup == NULL || wmember == NULL) {
        free(wgroup);
        free(wmember);
        return ST_INVALID_NAME;
    }
    member_info.lgrmi3_domainandname = wmember;
    rc = NetLocalGroupDelMembers(NULL, wgroup, 3, (LPBYTE)&member_info, 1);
    free(wgroup);
    free(wmember);
    if (rc != NERR_Success) {
        return map_error(rc);
    }
    return ST_OK;
}

int32_t blood_win_acct_list_group_members(const uint8_t *group,
                                          size_t group_len, uint8_t *out,
                                          size_t out_cap) {
    wchar_t *wgroup;
    writer_t w;
    DWORD_PTR resume = 0;
    DWORD rc;

    if (bad_name_arg(group, group_len)) {
        return ST_INVALID_NAME;
    }
    if (out == NULL && out_cap > 0) {
        return ST_INVALID_NAME;
    }
    wgroup = utf8_to_wide(group, group_len);
    if (wgroup == NULL) {
        return ST_INVALID_NAME;
    }
    wr_init(&w, out, out_cap);
    wr_u32(&w, 0);
    wr_u32(&w, 0);
    {
        size_t entries_seen = 0;
        int iteration;
        int done = 0;
        int32_t result = ST_OK;
        for (iteration = 0; iteration < MAX_ENUM_ITERATIONS; iteration++) {
            LPBYTE raw = NULL;
            LOCALGROUP_MEMBERS_INFO_3 *members = NULL;
            DWORD entries_read = 0;
            DWORD total_entries = 0;
            DWORD i;
            rc = NetLocalGroupGetMembers(NULL, wgroup, 3, &raw, (DWORD)-1,
                                         &entries_read, &total_entries,
                                         &resume);
            if (rc != NERR_Success && rc != ERROR_MORE_DATA) {
                if (raw != NULL) {
                    NetApiBufferFree(raw);
                }
                result = map_error(rc);
                break;
            }
            if (raw == NULL && entries_read > 0) {
                result = -(int32_t)ERROR_INVALID_DATA;
                break;
            }
            if ((size_t)entries_read >
                (size_t)MAX_ENUM_ENTRIES - entries_seen) {
                if (raw != NULL) {
                    NetApiBufferFree(raw);
                }
                result = -(int32_t)ERROR_INVALID_DATA;
                break;
            }
            entries_seen += (size_t)entries_read;
            members = (LOCALGROUP_MEMBERS_INFO_3 *)raw;
            for (i = 0; i < entries_read; i++) {
                wr_field_wide(&w, members[i].lgrmi3_domainandname);
                wr_bump_count(&w);
                if (w.failed) {
                    break;
                }
            }
            if (raw != NULL) {
                NetApiBufferFree(raw);
            }
            if (w.failed) {
                result = finish_pack(&w);
                break;
            }
            if (rc != ERROR_MORE_DATA) {
                done = 1;
                break;
            }
        }
        if (result == ST_OK && !done) {
            result = -(int32_t)ERROR_MORE_DATA;
        }
        free(wgroup);
        if (result != ST_OK) {
            return result;
        }
        return finish_pack(&w);
    }
}
