/* win_cred: Windows Credential Manager (advapi32) backend.
 *
 * Blood passes UTF-8 byte slices; this shim converts to UTF-16 (`W` APIs)
 * and packs results back into a caller-owned byte buffer:
 *
 *   read:       u32 total_len | u32 cred_type | u32 persist |
 *               field(target) field(user_name) field(comment) field(secret)
 *   enumerate:  u32 total_len | u32 count |
 *               per entry: u32 cred_type | u32 persist |
 *               field(target) field(user_name) field(comment)
 *
 * where field(x) is `u32 len | len raw bytes` (UTF-8 text, or the raw
 * credential blob for the secret). All integers are little-endian.
 *
 * If the output buffer is too small the shim returns status 7 and stores
 * the required total length in the first four bytes, so Blood can retry
 * with a right-sized buffer.
 *
 * Status codes: 0 ok, 1 unsupported, 2 not found, 3 access denied,
 * 4 invalid target, 5 payload too large, 6 locked, 7 buffer too small,
 * negative = -(Win32 error code) for CredError.SystemError.
 *
 * No secret byte is ever copied into a diagnostic; error paths return
 * only the numeric status.
 */
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0600
#endif
#include <windows.h>
#include <wincred.h>

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define ST_OK 0
#define ST_UNSUPPORTED 1
#define ST_NOT_FOUND 2
#define ST_ACCESS_DENIED 3
#define ST_INVALID 4
#define ST_TOO_LARGE 5
#define ST_LOCKED 6
#define ST_BUFFER_TOO_SMALL 7

/* CRED_MAX_CREDENTIAL_BLOB_SIZE from wincred.h (2560). */
#define BLOOD_CRED_MAX_BLOB 2560u

/* The SDK has no ERROR_RPC_SERVER_UNAVAILABLE / ERROR_RPC_SERVER_NOT_AVAILABLE
 * macros; the RPC status codes are RPC_S_SERVER_UNAVAILABLE (1722) and
 * RPC_S_NOT_LISTENING (1715), and they may not be pulled in by windows.h
 * alone, so fall back to the numeric values. */
#ifndef RPC_S_SERVER_UNAVAILABLE
#define RPC_S_SERVER_UNAVAILABLE 1722L
#endif
#ifndef RPC_S_NOT_LISTENING
#define RPC_S_NOT_LISTENING 1715L
#endif

static int32_t map_error(DWORD err) {
    switch (err) {
    case ERROR_NOT_FOUND:
        return ST_NOT_FOUND;
    case ERROR_ACCESS_DENIED:
    case ERROR_LOGON_FAILURE:
        return ST_ACCESS_DENIED;
    case ERROR_INVALID_PARAMETER:
    case ERROR_BAD_ARGUMENTS:
        return ST_INVALID;
    case ERROR_NOT_SUPPORTED:
        return ST_UNSUPPORTED;
    case ERROR_LOCK_VIOLATION:
    case RPC_S_SERVER_UNAVAILABLE:
    case RPC_S_NOT_LISTENING:
        return ST_LOCKED;
    default:
        return -(int32_t)err;
    }
}

/* UTF-8 -> heap UTF-16 (NUL-terminated). Returns NULL on invalid input. */
static wchar_t *utf8_to_wide(const uint8_t *bytes, size_t len) {
    int wide_len;
    wchar_t *wide;
    if (len == 0) {
        wide = (wchar_t *)malloc(sizeof(wchar_t));
        if (wide != NULL) {
            wide[0] = L'\0';
        }
        return wide;
    }
    wide_len = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
                                   (const char *)bytes, (int)len, NULL, 0);
    if (wide_len <= 0) {
        return NULL;
    }
    wide = (wchar_t *)malloc(((size_t)wide_len + 1) * sizeof(wchar_t));
    if (wide == NULL) {
        return NULL;
    }
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
                            (const char *)bytes, (int)len, wide,
                            wide_len) <= 0) {
        free(wide);
        return NULL;
    }
    wide[wide_len] = L'\0';
    return wide;
}

static int has_nul(const uint8_t *bytes, size_t len) {
    size_t i;
    for (i = 0; i < len; i++) {
        if (bytes[i] == 0) {
            return 1;
        }
    }
    return 0;
}

/* --- output packing ---------------------------------------------------- */

typedef struct {
    uint8_t *buf;
    size_t cap;
    size_t pos;
    int overflow;
} writer_t;

static void wr_u32(writer_t *w, uint32_t value) {
    if (w->pos + 4 > w->cap) {
        w->overflow = 1;
        w->pos += 4;
        return;
    }
    w->buf[w->pos] = (uint8_t)(value & 0xffu);
    w->buf[w->pos + 1] = (uint8_t)((value >> 8) & 0xffu);
    w->buf[w->pos + 2] = (uint8_t)((value >> 16) & 0xffu);
    w->buf[w->pos + 3] = (uint8_t)((value >> 24) & 0xffu);
    w->pos += 4;
}

static void wr_bytes(writer_t *w, const void *data, size_t len) {
    if (w->pos + len > w->cap) {
        w->overflow = 1;
        w->pos += len;
        return;
    }
    if (len > 0) {
        memcpy(w->buf + w->pos, data, len);
    }
    w->pos += len;
}

static void wr_field_bytes(writer_t *w, const void *data, size_t len) {
    wr_u32(w, (uint32_t)len);
    wr_bytes(w, data, len);
}

/* Wide string -> UTF-8 bytes appended as a length-prefixed field. */
static void wr_field_wide(writer_t *w, const wchar_t *text) {
    int needed;
    char *tmp;
    if (text == NULL) {
        wr_field_bytes(w, "", 0);
        return;
    }
    needed = WideCharToMultiByte(CP_UTF8, 0, text, -1, NULL, 0, NULL, NULL);
    if (needed <= 0) {
        wr_field_bytes(w, "", 0);
        return;
    }
    tmp = (char *)malloc((size_t)needed);
    if (tmp == NULL) {
        wr_field_bytes(w, "", 0);
        return;
    }
    if (WideCharToMultiByte(CP_UTF8, 0, text, -1, tmp, needed, NULL,
                            NULL) <= 0) {
        free(tmp);
        wr_field_bytes(w, "", 0);
        return;
    }
    /* `needed` includes the NUL terminator; drop it. */
    wr_field_bytes(w, tmp, (size_t)needed - 1);
    free(tmp);
}

static int32_t finish_pack(writer_t *w) {
    if (w->overflow) {
        if (w->cap >= 4) {
            uint32_t need = (uint32_t)w->pos;
            w->buf[0] = (uint8_t)(need & 0xffu);
            w->buf[1] = (uint8_t)((need >> 8) & 0xffu);
            w->buf[2] = (uint8_t)((need >> 16) & 0xffu);
            w->buf[3] = (uint8_t)((need >> 24) & 0xffu);
        }
        return ST_BUFFER_TOO_SMALL;
    }
    /* Back-fill total_len at offset 0. */
    if (w->cap >= 4) {
        uint32_t total = (uint32_t)w->pos;
        w->buf[0] = (uint8_t)(total & 0xffu);
        w->buf[1] = (uint8_t)((total >> 8) & 0xffu);
        w->buf[2] = (uint8_t)((total >> 16) & 0xffu);
        w->buf[3] = (uint8_t)((total >> 24) & 0xffu);
    }
    return ST_OK;
}

/* --- entry points ------------------------------------------------------ */

int32_t blood_win_cred_available(void) {
    /* CredEnumerateW returns an array of pointers to credentials. */
    PCREDENTIALW *creds = NULL;
    DWORD count = 0;
    /* A successful enumerate (or "no credentials", ERROR_NOT_FOUND) proves
     * the Credential Manager API is callable in this session. A locked /
     * non-interactive session fails with access-denied / RPC errors and
     * probes cleanly as unavailable instead of crashing. */
    if (CredEnumerateW(NULL, 0, &count, &creds)) {
        CredFree(creds);
        return 1;
    }
    return GetLastError() == ERROR_NOT_FOUND ? 1 : 0;
}

int32_t blood_win_cred_read(const uint8_t *target, size_t target_len,
                            int32_t cred_type, uint8_t *out, size_t out_cap) {
    wchar_t *wide_target;
    PCREDENTIALW cred = NULL;
    writer_t w;
    int32_t status;

    if (target == NULL || target_len == 0 || has_nul(target, target_len)) {
        return ST_INVALID;
    }
    wide_target = utf8_to_wide(target, target_len);
    if (wide_target == NULL) {
        return ST_INVALID;
    }
    if (!CredReadW(wide_target, (DWORD)cred_type, 0, &cred)) {
        int32_t mapped = map_error(GetLastError());
        free(wide_target);
        return mapped;
    }
    free(wide_target);

    w.buf = out;
    w.cap = out_cap;
    w.pos = 0;
    w.overflow = 0;
    wr_u32(&w, 0); /* total_len placeholder */
    wr_u32(&w, (uint32_t)cred->Type);
    wr_u32(&w, (uint32_t)cred->Persist);
    wr_field_wide(&w, cred->TargetName);
    wr_field_wide(&w, cred->UserName);
    wr_field_wide(&w, cred->Comment);
    if (cred->CredentialBlobSize > 0 && cred->CredentialBlob != NULL) {
        wr_field_bytes(&w, cred->CredentialBlob, cred->CredentialBlobSize);
    } else {
        wr_field_bytes(&w, "", 0);
    }
    status = finish_pack(&w);
    CredFree(cred);
    return status;
}

int32_t blood_win_cred_write(const uint8_t *target, size_t target_len,
                             const uint8_t *user_name, size_t user_len,
                             const uint8_t *comment, size_t comment_len,
                             const uint8_t *secret, size_t secret_len,
                             int32_t cred_type, int32_t persist) {
    wchar_t *wide_target;
    wchar_t *wide_user;
    wchar_t *wide_comment;
    CREDENTIALW cred;
    int32_t status = ST_OK;

    if (target == NULL || target_len == 0 || has_nul(target, target_len) ||
        has_nul(user_name, user_len) || has_nul(comment, comment_len)) {
        return ST_INVALID;
    }
    if (secret_len > BLOOD_CRED_MAX_BLOB) {
        return ST_TOO_LARGE;
    }
    wide_target = utf8_to_wide(target, target_len);
    wide_user = utf8_to_wide(user_name, user_len);
    wide_comment = utf8_to_wide(comment, comment_len);
    if (wide_target == NULL || wide_user == NULL || wide_comment == NULL) {
        free(wide_target);
        free(wide_user);
        free(wide_comment);
        return ST_INVALID;
    }

    memset(&cred, 0, sizeof(cred));
    cred.Type = (DWORD)cred_type;
    cred.TargetName = wide_target;
    cred.Comment = comment_len > 0 ? wide_comment : NULL;
    cred.Persist = (DWORD)persist;
    cred.CredentialBlobSize = (DWORD)secret_len;
    cred.CredentialBlob = secret_len > 0 ? (LPBYTE)secret : NULL;
    cred.UserName = user_len > 0 ? wide_user : NULL;

    if (!CredWriteW(&cred, 0)) {
        status = map_error(GetLastError());
    }
    /* The blob is borrowed, not copied, by CredWriteW; nothing to wipe. */
    SecureZeroMemory(&cred, sizeof(cred));
    free(wide_target);
    free(wide_user);
    free(wide_comment);
    return status;
}

int32_t blood_win_cred_delete(const uint8_t *target, size_t target_len,
                              int32_t cred_type) {
    wchar_t *wide_target;
    int32_t status = ST_OK;

    if (target == NULL || target_len == 0 || has_nul(target, target_len)) {
        return ST_INVALID;
    }
    wide_target = utf8_to_wide(target, target_len);
    if (wide_target == NULL) {
        return ST_INVALID;
    }
    if (!CredDeleteW(wide_target, (DWORD)cred_type, 0)) {
        status = map_error(GetLastError());
    }
    free(wide_target);
    return status;
}

int32_t blood_win_cred_enumerate(const uint8_t *filter, size_t filter_len,
                                 uint8_t *out, size_t out_cap) {
    wchar_t *wide_filter = NULL;
    /* CredEnumerateW returns an array of pointers to credentials. */
    PCREDENTIALW *creds = NULL;
    DWORD count = 0;
    DWORD i;
    writer_t w;
    int32_t status;

    if (filter_len > 0) {
        if (filter == NULL || has_nul(filter, filter_len)) {
            return ST_INVALID;
        }
        wide_filter = utf8_to_wide(filter, filter_len);
        if (wide_filter == NULL) {
            return ST_INVALID;
        }
    }

    if (!CredEnumerateW(wide_filter, 0, &count, &creds)) {
        DWORD err = GetLastError();
        free(wide_filter);
        if (err == ERROR_NOT_FOUND) {
            /* No matches: a successful empty enumeration, not an error. */
            w.buf = out;
            w.cap = out_cap;
            w.pos = 0;
            w.overflow = 0;
            wr_u32(&w, 0);
            wr_u32(&w, 0);
            return finish_pack(&w);
        }
        return map_error(err);
    }
    free(wide_filter);

    w.buf = out;
    w.cap = out_cap;
    w.pos = 0;
    w.overflow = 0;
    wr_u32(&w, 0); /* total_len placeholder */
    wr_u32(&w, (uint32_t)count);
    for (i = 0; i < count; i++) {
        wr_u32(&w, (uint32_t)creds[i]->Type);
        wr_u32(&w, (uint32_t)creds[i]->Persist);
        wr_field_wide(&w, creds[i]->TargetName);
        wr_field_wide(&w, creds[i]->UserName);
        wr_field_wide(&w, creds[i]->Comment);
    }
    status = finish_pack(&w);
    CredFree(creds);
    return status;
}
