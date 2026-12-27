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
 * negative = -(Win32 error code) for CredError.SystemError. Win32 codes
 * that are 0 or do not fit a positive i32 magnitude saturate to
 * -INT32_MAX (Blood maps that to SystemError(2147483647)) so they can
 * never collide with the positive sentinels 1..7 or report success.
 *
 * No secret byte is ever copied into a diagnostic; error paths return
 * only the numeric status. Credential blobs returned by CredReadW /
 * CredEnumerateW are wiped with SecureZeroMemory before CredFree,
 * because CredFree does not guarantee zeroing them.
 */
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0600
#endif
#include <windows.h>
#include <wincred.h>

#include <limits.h>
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

/* The SDK's `CRED_MAX_CREDENTIAL_BLOB_SIZE` is already (5 * 512) == 2560. */
#ifdef CRED_MAX_CREDENTIAL_BLOB_SIZE
#define BLOOD_CRED_MAX_BLOB ((unsigned)CRED_MAX_CREDENTIAL_BLOB_SIZE)
#else
#define BLOOD_CRED_MAX_BLOB 2560u
#endif
_Static_assert(BLOOD_CRED_MAX_BLOB == 2560u,
               "BLOOD_CRED_MAX_BLOB must stay tied to CRED_MAX_CREDENTIAL_BLOB_SIZE (5 * 512)");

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
#ifndef ERROR_NO_SUCH_LOGON_SESSION
#define ERROR_NO_SUCH_LOGON_SESSION 1312L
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
    case ERROR_NO_SUCH_LOGON_SESSION:
    case RPC_S_SERVER_UNAVAILABLE:
    case RPC_S_NOT_LISTENING:
        return ST_LOCKED;
    default:
        break;
    }
    /* err == 0 would otherwise report success on a failure path, and
     * err > INT32_MAX (SEC_E_* / NTE_* / HRESULTs) would negate to a
     * positive value colliding with sentinels 1..7 (and negating
     * 0x80000000 as int32_t is UB). Saturate to -INT32_MAX. */
    if (err == 0 || err > (DWORD)INT32_MAX) {
        return -INT32_MAX;
    }
    return -(int32_t)err;
}

/* Zero a credential blob before CredFree (which does not guarantee
 * zeroing). Safe on NULL credentials / NULL or empty blobs. */
static void wipe_cred_blob(PCREDENTIALW cred) {
    if (cred != NULL && cred->CredentialBlob != NULL && cred->CredentialBlobSize > 0) {
        SecureZeroMemory(cred->CredentialBlob, cred->CredentialBlobSize);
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
    if (bytes == NULL || len > (size_t)INT_MAX) {
        return NULL;
    }
    wide_len = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
                                   (const char *)bytes, (int)len, NULL, 0);
    if (wide_len <= 0) {
        return NULL;
    }
    if ((size_t)wide_len + 1 > SIZE_MAX / sizeof(wchar_t)) {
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
    if (bytes == NULL) {
        return len > 0 ? 1 : 0;
    }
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
    int overflow;      /* buffer too small: pos keeps counting the need */
    int size_overflow; /* a length / total would exceed UINT32_MAX */
    int32_t error;     /* sticky conversion failure (ST_INVALID / OOM) */
} writer_t;

static void writer_init(writer_t *w, uint8_t *buf, size_t cap) {
    w->buf = buf;
    w->cap = cap;
    w->pos = 0;
    w->overflow = 0;
    w->size_overflow = 0;
    w->error = ST_OK;
}

/* Account for `len` bytes without copying when they do not fit. Uses
 * subtraction form (never `pos + len`) so the check cannot wrap, and
 * rejects lengths that would push the packed total past UINT32_MAX
 * (the on-wire length fields are u32). */
static void wr_bytes(writer_t *w, const void *data, size_t len) {
    if (w->size_overflow) {
        w->overflow = 1;
        return;
    }
    if (len > (size_t)UINT32_MAX || w->pos > (size_t)UINT32_MAX - len) {
        w->size_overflow = 1;
        w->overflow = 1;
        return;
    }
    if (w->pos > w->cap || len > w->cap - w->pos) {
        w->overflow = 1;
        w->pos += len;
        return;
    }
    if (len > 0) {
        memcpy(w->buf + w->pos, data, len);
    }
    w->pos += len;
}

static void wr_u32(writer_t *w, uint32_t value) {
    uint8_t bytes[4];
    bytes[0] = (uint8_t)(value & 0xffu);
    bytes[1] = (uint8_t)((value >> 8) & 0xffu);
    bytes[2] = (uint8_t)((value >> 16) & 0xffu);
    bytes[3] = (uint8_t)((value >> 24) & 0xffu);
    wr_bytes(w, bytes, sizeof(bytes));
}

static void wr_field_bytes(writer_t *w, const void *data, size_t len) {
    if (len > (size_t)UINT32_MAX) {
        w->size_overflow = 1;
        w->overflow = 1;
        return;
    }
    wr_u32(w, (uint32_t)len);
    /* On the overflow path wr_bytes does not dereference `data`, so a
     * placeholder pointer is safe when the field does not fit. */
    wr_bytes(w, data, len);
}

/* Wide string -> UTF-8 bytes appended as a length-prefixed field.
 * Conversion failure (including lone surrogates, via
 * WC_ERR_INVALID_CHARS) or OOM sets a sticky writer error instead of
 * silently writing "" — a blank field would corrupt the credential
 * Blood hands back. When the buffer already overflowed, only the
 * length is needed for the retry size, so no copy is allocated. */
static void wr_field_wide(writer_t *w, const wchar_t *text) {
    int needed;
    char *tmp;
    if (text == NULL) {
        wr_field_bytes(w, "", 0);
        return;
    }
    if (w->error != ST_OK || w->size_overflow) {
        wr_field_bytes(w, "", 0);
        return;
    }
    needed = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text, -1,
                                 NULL, 0, NULL, NULL);
    if (needed <= 0) {
        w->error = ST_INVALID;
        wr_field_bytes(w, "", 0);
        return;
    }
    /* `needed` includes the NUL terminator; drop it. */
    if (w->overflow) {
        wr_field_bytes(w, "", (size_t)needed - 1);
        return;
    }
    tmp = (char *)malloc((size_t)needed);
    if (tmp == NULL) {
        w->error = -(int32_t)ERROR_OUTOFMEMORY;
        wr_field_bytes(w, "", 0);
        return;
    }
    if (WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text, -1, tmp,
                            needed, NULL, NULL) <= 0) {
        SecureZeroMemory(tmp, (size_t)needed);
        free(tmp);
        w->error = ST_INVALID;
        wr_field_bytes(w, "", 0);
        return;
    }
    wr_field_bytes(w, tmp, (size_t)needed - 1);
    SecureZeroMemory(tmp, (size_t)needed);
    free(tmp);
}

static int32_t finish_pack(writer_t *w) {
    if (w->size_overflow) {
        return ST_TOO_LARGE;
    }
    if (w->error != ST_OK) {
        return w->error;
    }
    if (w->overflow) {
        if (w->cap >= 4) {
            /* pos <= UINT32_MAX here (size_overflow was rejected). */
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
    /* Targeted probe: enumerate only a filter that matches nothing
     * real, so availability probing never loads every user secret
     * into memory (CredEnumerateW populates CredentialBlob for every
     * entry it returns). A successful enumerate (or "no such
     * credential", ERROR_NOT_FOUND) proves the Credential Manager API
     * is callable in this session; a locked / non-interactive session
     * fails with access-denied / RPC errors and probes cleanly as
     * unavailable instead of crashing. */
    PCREDENTIALW *creds = NULL;
    DWORD count = 0;
    DWORD i;
    if (CredEnumerateW(L"blood-win-cred.__probe__", 0, &count, &creds)) {
        if (creds != NULL) {
            for (i = 0; i < count; i++) {
                wipe_cred_blob(creds[i]);
            }
        }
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
    if (out == NULL && out_cap > 0) {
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
    if (cred == NULL) {
        return ST_NOT_FOUND;
    }
    /* Generic / domain-password blobs are capped at
     * CRED_MAX_CREDENTIAL_BLOB_SIZE by the OS; a larger blob for those
     * types is not a credential this package can faithfully return.
     * Certificate blobs may legitimately be larger and are bounded by
     * the writer's u32 total (and Blood's 16 MiB packed cap on retry). */
    if ((cred->Type == CRED_TYPE_GENERIC ||
         cred->Type == CRED_TYPE_DOMAIN_PASSWORD ||
         cred->Type == CRED_TYPE_DOMAIN_VISIBLE_PASSWORD) &&
        cred->CredentialBlobSize > BLOOD_CRED_MAX_BLOB) {
        wipe_cred_blob(cred);
        CredFree(cred);
        return ST_TOO_LARGE;
    }

    writer_init(&w, out, out_cap);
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
    wipe_cred_blob(cred);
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
        (user_len > 0 && user_name == NULL) ||
        (comment_len > 0 && comment == NULL) ||
        (secret_len > 0 && secret == NULL) ||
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
    DWORD written = 0;
    DWORD i;
    writer_t w;
    int32_t status;

    if (out == NULL && out_cap > 0) {
        return ST_INVALID;
    }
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
            writer_init(&w, out, out_cap);
            wr_u32(&w, 0);
            wr_u32(&w, 0);
            return finish_pack(&w);
        }
        return map_error(err);
    }
    free(wide_filter);

    if (creds == NULL && count > 0) {
        return ST_INVALID;
    }
    /* Count only non-NULL entries so the packed count matches the rows
     * actually written (a NULL entry is skipped, never dereferenced). */
    if (creds != NULL) {
        for (i = 0; i < count; i++) {
            if (creds[i] != NULL) {
                written++;
            }
        }
    }

    writer_init(&w, out, out_cap);
    wr_u32(&w, 0); /* total_len placeholder */
    wr_u32(&w, (uint32_t)written);
    if (creds != NULL) {
        for (i = 0; i < count; i++) {
            if (creds[i] == NULL) {
                continue;
            }
            wr_u32(&w, (uint32_t)creds[i]->Type);
            wr_u32(&w, (uint32_t)creds[i]->Persist);
            wr_field_wide(&w, creds[i]->TargetName);
            wr_field_wide(&w, creds[i]->UserName);
            wr_field_wide(&w, creds[i]->Comment);
        }
    }
    status = finish_pack(&w);
    /* CredEnumerateW populates CredentialBlob for every entry even
     * though only metadata is packed: wipe all blobs before freeing. */
    if (creds != NULL) {
        for (i = 0; i < count; i++) {
            wipe_cred_blob(creds[i]);
        }
    }
    CredFree(creds);
    return status;
}
