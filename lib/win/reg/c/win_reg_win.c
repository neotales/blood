/* win_reg: Windows Registry (advapi32) backend.
 *
 * Blood passes UTF-8 byte slices; this shim converts to UTF-16 (`W` APIs)
 * and packs results back into a caller-owned byte buffer:
 *
 *   get:           u32 total | u32 type | field(payload)
 *   list_subkeys:  u32 total | u32 count | field(name)...
 *   list_values:   u32 total | u32 count |
 *                  per entry: field(name) | u32 type | field(payload)
 *
 * where field(x) is `u32 len | len raw bytes` and payload is the value
 * encoding shared with `set`:
 *   Sz/ExpandSz: raw UTF-8 bytes (no NUL)
 *   Dword:       4 little-endian bytes
 *   Qword:       8 little-endian bytes
 *   Binary:      raw bytes
 *   MultiSz:     u32 count | field(each string)...
 *
 * Type codes: 1 Sz, 2 ExpandSz, 3 Dword, 4 Qword, 5 Binary, 6 MultiSz.
 * If the output buffer is too small the shim returns status 7 and stores
 * the required total length in the first four bytes, so Blood can retry.
 *
 * Status codes: 0 ok, 1 unsupported, 2 not found, 3 access denied,
 * 4 invalid key, 5 invalid value, 6 type mismatch, 7 buffer too small,
 * negative = -(Win32 error code) for RegError.SystemError (a positive
 * Win32 code whose magnitude does not fit i32, and any non-positive
 * LSTATUS on a failure path, saturate to -INT32_MAX so the value can
 * never collide with the positive sentinels 1..7, e.g. a spurious
 * buffer-too-small retry, and negating 0x80000000 cannot UB).
 *
 * Limits (matching native.blood): a single value's raw data and a
 * single packed result are capped at 16 MiB; listings are capped at
 * 65536 entries and value/subkey names at 32768 UTF-16 code units
 * (Win32 allows value names up to 16383).
 */
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0600
#endif
#include <windows.h>

#include <limits.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define ST_OK 0
#define ST_UNSUPPORTED 1
#define ST_NOT_FOUND 2
#define ST_ACCESS_DENIED 3
#define ST_INVALID_KEY 4
#define ST_INVALID_VALUE 5
#define ST_TYPE_MISMATCH 6
#define ST_BUFFER_TOO_SMALL 7

#define VT_SZ 1u
#define VT_EXPAND_SZ 2u
#define VT_DWORD 3u
#define VT_QWORD 4u
#define VT_BINARY 5u
#define VT_MULTI_SZ 6u

#define MAX_DATA_BYTES (16u * 1024u * 1024u)
#define MAX_ENTRIES 65536u
#define MAX_NAME_CHARS 32768u

static int32_t map_error(LSTATUS err) {
    switch (err) {
    case ERROR_FILE_NOT_FOUND:
    case ERROR_PATH_NOT_FOUND:
        return ST_NOT_FOUND;
    case ERROR_ACCESS_DENIED:
        return ST_ACCESS_DENIED;
    case ERROR_INVALID_PARAMETER:
    case ERROR_BAD_ARGUMENTS:
        return ST_INVALID_KEY;
    case ERROR_NOT_SUPPORTED:
        return ST_UNSUPPORTED;
    default:
        break;
    }
    /* err == 0 would otherwise report success on a failure path, and a
     * negative (HRESULT-like) LSTATUS negated as int32_t is UB or wraps
     * positive. Saturate to -INT32_MAX (Blood maps it to
     * SystemError(2147483647)). */
    if (err <= 0) {
        return -INT32_MAX;
    }
    return -(int32_t)err;
}

static HKEY hive_from_index(int32_t idx) {
    switch (idx) {
    case 0: return HKEY_LOCAL_MACHINE;
    case 1: return HKEY_CURRENT_USER;
    case 2: return HKEY_CLASSES_ROOT;
    case 3: return HKEY_USERS;
    case 4: return HKEY_CURRENT_CONFIG;
    default: return NULL;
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

/* NULL with len>0 is invalid; NULL with len 0 is fine. */
static int null_or_nul(const uint8_t *bytes, size_t len) {
    if (bytes == NULL) {
        return len > 0;
    }
    return has_nul(bytes, len);
}

/* --- output packing ---------------------------------------------------- */

typedef struct {
    uint8_t *buf;
    size_t cap;
    size_t pos;
    int overflow;      /* buffer too small: pos keeps counting the need */
    int size_overflow; /* a length / total would exceed UINT32_MAX */
    int32_t error;     /* sticky conversion failure (ST_INVALID_VALUE / OOM) */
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

/* Wide string segment (chars code units, not NUL-terminated) -> UTF-8
 * bytes appended as a length-prefixed field. Conversion failure
 * (including unpaired surrogates, via WC_ERR_INVALID_CHARS) or OOM sets
 * a sticky writer error instead of silently writing "" — a blank field
 * would corrupt the name Blood hands back. When the buffer already
 * overflowed, only the length is needed for the retry size, so no copy
 * is allocated. */
static void wr_field_wide_seg(writer_t *w, const wchar_t *text, size_t chars) {
    int needed;
    char *tmp;
    if (text == NULL || chars == 0) {
        wr_field_bytes(w, "", 0);
        return;
    }
    if (w->error != ST_OK || w->size_overflow) {
        wr_field_bytes(w, "", 0);
        return;
    }
    if (chars > (size_t)INT_MAX) {
        w->error = ST_INVALID_VALUE;
        wr_field_bytes(w, "", 0);
        return;
    }
    needed = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text,
                                 (int)chars, NULL, 0, NULL, NULL);
    if (needed <= 0) {
        w->error = ST_INVALID_VALUE;
        wr_field_bytes(w, "", 0);
        return;
    }
    if (w->overflow) {
        wr_field_bytes(w, "", (size_t)needed);
        return;
    }
    tmp = (char *)malloc((size_t)needed);
    if (tmp == NULL) {
        w->error = -(int32_t)ERROR_OUTOFMEMORY;
        wr_field_bytes(w, "", 0);
        return;
    }
    if (WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text,
                            (int)chars, tmp, needed, NULL, NULL) <= 0) {
        free(tmp);
        w->error = ST_INVALID_VALUE;
        wr_field_bytes(w, "", 0);
        return;
    }
    wr_field_bytes(w, tmp, (size_t)needed);
    free(tmp);
}

static int32_t finish_pack(writer_t *w) {
    if (w->size_overflow) {
        return ST_INVALID_VALUE;
    }
    if (w->error != ST_OK) {
        return w->error;
    }
    if (w->overflow) {
        if (w->cap >= 4 && w->buf != NULL) {
            /* pos <= UINT32_MAX here (size_overflow was rejected). */
            uint32_t need = (uint32_t)w->pos;
            w->buf[0] = (uint8_t)(need & 0xffu);
            w->buf[1] = (uint8_t)((need >> 8) & 0xffu);
            w->buf[2] = (uint8_t)((need >> 16) & 0xffu);
            w->buf[3] = (uint8_t)((need >> 24) & 0xffu);
        }
        return ST_BUFFER_TOO_SMALL;
    }
    if (w->cap >= 4 && w->buf != NULL) {
        uint32_t total = (uint32_t)w->pos;
        w->buf[0] = (uint8_t)(total & 0xffu);
        w->buf[1] = (uint8_t)((total >> 8) & 0xffu);
        w->buf[2] = (uint8_t)((total >> 16) & 0xffu);
        w->buf[3] = (uint8_t)((total >> 24) & 0xffu);
    }
    return ST_OK;
}

/* Back-fill the entry count at offset 4 (written by wr_u32(0) first). */
static void writer_backfill_count(writer_t *w, uint32_t count) {
    if (w->cap >= 8 && w->buf != NULL) {
        w->buf[4] = (uint8_t)(count & 0xffu);
        w->buf[5] = (uint8_t)((count >> 8) & 0xffu);
        w->buf[6] = (uint8_t)((count >> 16) & 0xffu);
        w->buf[7] = (uint8_t)((count >> 24) & 0xffu);
    }
}

/* --- growable byte buffer for payload blobs ---------------------------- */

typedef struct {
    uint8_t *data;
    size_t len;
    size_t cap;
    int oom;     /* allocation failure */
    int invalid; /* conversion / malformed-data failure */
} blob_t;

static void blob_init(blob_t *b) {
    b->data = NULL;
    b->len = 0;
    b->cap = 0;
    b->oom = 0;
    b->invalid = 0;
}

static void blob_put(blob_t *b, const void *src, size_t n) {
    uint8_t *grown;
    size_t need;
    if (b->oom || b->invalid || n == 0) {
        return;
    }
    if (src == NULL) {
        b->invalid = 1;
        return;
    }
    if (n > SIZE_MAX - b->len) {
        b->oom = 1;
        return;
    }
    need = b->len + n;
    if (need > b->cap) {
        size_t ncap = b->cap == 0 ? 64 : b->cap;
        while (ncap < need) {
            if (ncap > SIZE_MAX / 2) {
                ncap = need;
                break;
            }
            ncap *= 2;
        }
        grown = (uint8_t *)realloc(b->data, ncap);
        if (grown == NULL) {
            b->oom = 1;
            return;
        }
        b->data = grown;
        b->cap = ncap;
    }
    memcpy(b->data + b->len, src, n);
    b->len += n;
}

static void blob_u32(blob_t *b, uint32_t v) {
    uint8_t bytes[4];
    bytes[0] = (uint8_t)(v & 0xffu);
    bytes[1] = (uint8_t)((v >> 8) & 0xffu);
    bytes[2] = (uint8_t)((v >> 16) & 0xffu);
    bytes[3] = (uint8_t)((v >> 24) & 0xffu);
    blob_put(b, bytes, 4);
}

/* Wide segment -> length-prefixed UTF-8 field in a blob. Conversion
 * failure (WC_ERR_INVALID_CHARS) sets `invalid`; OOM sets `oom`. Neither
 * is silently turned into an empty field. */
static void blob_field_wide_seg(blob_t *b, const wchar_t *text, size_t chars) {
    int needed;
    char *tmp;
    if (text == NULL || chars == 0) {
        blob_u32(b, 0);
        return;
    }
    if (b->oom || b->invalid) {
        return;
    }
    if (chars > (size_t)INT_MAX) {
        b->invalid = 1;
        return;
    }
    needed = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text,
                                 (int)chars, NULL, 0, NULL, NULL);
    if (needed <= 0) {
        b->invalid = 1;
        return;
    }
    tmp = (char *)malloc((size_t)needed);
    if (tmp == NULL) {
        b->oom = 1;
        return;
    }
    if (WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text,
                            (int)chars, tmp, needed, NULL, NULL) <= 0) {
        free(tmp);
        b->invalid = 1;
        return;
    }
    blob_u32(b, (uint32_t)needed);
    blob_put(b, tmp, (size_t)needed);
    free(tmp);
}

/* Map a REG_* type to our VT_* code, or 0 when unsupported here. */
static uint32_t vt_of(DWORD reg_type) {
    switch (reg_type) {
    case REG_SZ: return VT_SZ;
    case REG_EXPAND_SZ: return VT_EXPAND_SZ;
    case REG_DWORD: return VT_DWORD;
    case REG_QWORD: return VT_QWORD;
    case REG_BINARY: return VT_BINARY;
    case REG_MULTI_SZ: return VT_MULTI_SZ;
    default: return 0;
    }
}

/* Build the Blood payload blob for one registry value. Returns 0 on ok,
 * 1 on an unrepresented REG_* type (VT type mismatch marker via *vt,
 * 0 = unknown), -1 on allocation failure, -2 on malformed stored data
 * (odd UTF-16 byte length, short DWORD/QWORD, size over the 16 MiB cap,
 * or a string conversion failure). Registry strings are not guaranteed
 * NUL-terminated: SZ/EXPAND_SZ are truncated at the first NUL, and a
 * MULTI_SZ trailing element without its terminator is preserved while
 * the empty-string double-NUL ends the list. */
static int build_payload(DWORD reg_type, const uint8_t *data, size_t size,
                         blob_t *out, uint32_t *vt) {
    blob_init(out);
    *vt = vt_of(reg_type);
    if (*vt == 0) {
        return 1;
    }
    if (size > (size_t)MAX_DATA_BYTES) {
        return -2;
    }
    switch (reg_type) {
    case REG_SZ:
    case REG_EXPAND_SZ: {
        size_t chars;
        size_t eff;
        const wchar_t *text = (const wchar_t *)data;
        int needed;
        char *tmp;
        if (size % sizeof(wchar_t) != 0) {
            return -2;
        }
        if (size > 0 && data == NULL) {
            return -2;
        }
        chars = size / sizeof(wchar_t);
        eff = 0;
        while (eff < chars && text[eff] != L'\0') {
            eff += 1;
        }
        chars = eff;
        if (chars == 0) {
            return 0;
        }
        if (chars > (size_t)INT_MAX) {
            return -2;
        }
        needed = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text,
                                     (int)chars, NULL, 0, NULL, NULL);
        if (needed <= 0) {
            return -2;
        }
        tmp = (char *)malloc((size_t)needed);
        if (tmp == NULL) {
            return -1;
        }
        if (WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text,
                                (int)chars, tmp, needed, NULL,
                                NULL) <= 0) {
            free(tmp);
            return -2;
        }
        blob_put(out, tmp, (size_t)needed);
        free(tmp);
        break;
    }
    case REG_DWORD: {
        DWORD v = 0;
        if (size < sizeof(DWORD) || data == NULL) {
            return -2;
        }
        memcpy(&v, data, sizeof(DWORD));
        blob_put(out, &v, sizeof(DWORD));
        break;
    }
    case REG_QWORD: {
        ULONGLONG v = 0;
        if (size < sizeof(ULONGLONG) || data == NULL) {
            return -2;
        }
        memcpy(&v, data, sizeof(ULONGLONG));
        blob_put(out, &v, sizeof(ULONGLONG));
        break;
    }
    case REG_BINARY:
        if (size > 0 && data == NULL) {
            return -2;
        }
        if (size > 0) {
            blob_put(out, data, size);
        }
        break;
    case REG_MULTI_SZ: {
        size_t chars;
        const wchar_t *text = (const wchar_t *)data;
        size_t start = 0;
        size_t i;
        uint32_t count = 0;
        int terminated = 0;
        blob_t body;
        if (size % sizeof(wchar_t) != 0) {
            return -2;
        }
        if (size > 0 && data == NULL) {
            return -2;
        }
        chars = size / sizeof(wchar_t);
        blob_init(&body);
        for (i = 0; i < chars; i++) {
            if (text[i] == L'\0') {
                if (i == start) {
                    /* Empty string: the double-NUL list terminator. */
                    terminated = 1;
                    break;
                }
                if (count >= MAX_ENTRIES) {
                    free(body.data);
                    return -2;
                }
                blob_field_wide_seg(&body, text + start, i - start);
                if (body.oom || body.invalid) {
                    int rc = body.oom ? -1 : -2;
                    free(body.data);
                    return rc;
                }
                count += 1;
                start = i + 1;
            }
        }
        if (!terminated && start < chars) {
            /* Unterminated trailing element: keep it, do not drop it. */
            if (count >= MAX_ENTRIES) {
                free(body.data);
                return -2;
            }
            blob_field_wide_seg(&body, text + start, chars - start);
            if (body.oom || body.invalid) {
                int rc = body.oom ? -1 : -2;
                free(body.data);
                return rc;
            }
            count += 1;
        }
        blob_u32(out, count);
        if (body.len > 0) {
            blob_put(out, body.data, body.len);
        }
        free(body.data);
        break;
    }
    default:
        return 1;
    }
    if (out->invalid) {
        return -2;
    }
    return out->oom ? -1 : 0;
}

/* --- key open helpers -------------------------------------------------- */

/* Open `subkey` under `hive` with an explicit `access` mask
 * (KEY_QUERY_VALUE for reads, KEY_ENUMERATE_SUB_KEYS for enumeration,
 * KEY_SET_VALUE for writes — RegEnumKeyExW fails with
 * ERROR_ACCESS_DENIED without KEY_ENUMERATE_SUB_KEYS). When len==0 the
 * hive root itself is used (not owned). When `create` is set, missing
 * keys (and parents) are created. Returns a status code; on ST_OK *out
 * is set and *owned says whether to RegCloseKey it. */
static int32_t open_key(HKEY hive, const uint8_t *subkey, size_t subkey_len,
                        REGSAM access, int create, HKEY *out, int *owned) {
    wchar_t *wide;
    *out = hive;
    *owned = 0;
    if (subkey_len == 0) {
        return ST_OK;
    }
    if (null_or_nul(subkey, subkey_len)) {
        return ST_INVALID_KEY;
    }
    wide = utf8_to_wide(subkey, subkey_len);
    if (wide == NULL) {
        return ST_INVALID_KEY;
    }
    if (create) {
        DWORD disposition = 0;
        LSTATUS err = RegCreateKeyExW(hive, wide, 0, NULL,
                                      REG_OPTION_NON_VOLATILE, access, NULL,
                                      out, &disposition);
        free(wide);
        if (err != ERROR_SUCCESS) {
            *out = hive;
            return map_error(err);
        }
        *owned = 1;
        return ST_OK;
    }
    {
        LSTATUS err = RegOpenKeyExW(hive, wide, 0, access, out);
        free(wide);
        if (err != ERROR_SUCCESS) {
            *out = hive;
            return map_error(err);
        }
        *owned = 1;
        return ST_OK;
    }
}

static void close_key(HKEY key, int owned) {
    if (owned && key != NULL) {
        RegCloseKey(key);
    }
}

/* --- entry points ------------------------------------------------------ */

int32_t blood_win_reg_available(void) { return 1; }

/* Lightweight existence probe for `key_exists`: opens the key with
 * `RegOpenKeyExW` (via `open_key`, `KEY_QUERY_VALUE`) and closes it,
 * without enumerating any subkeys or values. Hive roots (empty
 * subkey) exist by definition. Returns the shared status codes. */
int32_t blood_win_reg_key_exists(int32_t hive_idx, const uint8_t *subkey,
                                 size_t subkey_len) {
    HKEY hive = hive_from_index(hive_idx);
    HKEY key = NULL;
    int owned = 0;
    int32_t status;

    if (hive == NULL || null_or_nul(subkey, subkey_len)) {
        return ST_INVALID_KEY;
    }
    status = open_key(hive, subkey, subkey_len, KEY_QUERY_VALUE, 0, &key,
                      &owned);
    if (status != ST_OK) {
        return status;
    }
    close_key(key, owned);
    return ST_OK;
}

int32_t blood_win_reg_get(int32_t hive_idx, const uint8_t *subkey,
                          size_t subkey_len, const uint8_t *name,
                          size_t name_len, uint8_t *out, size_t out_cap) {
    HKEY hive = hive_from_index(hive_idx);
    HKEY key = NULL;
    wchar_t *wide_name;
    int owned = 0;
    int32_t status;
    DWORD reg_type = 0;
    size_t data_cap = 256;
    size_t data_size = 0;
    uint8_t *data = NULL;
    blob_t payload;
    uint32_t vt = 0;
    int brc;
    int attempt;
    int done = 0;
    writer_t w;

    if (hive == NULL || null_or_nul(subkey, subkey_len)) {
        return ST_INVALID_KEY;
    }
    if (null_or_nul(name, name_len)) {
        return ST_INVALID_VALUE;
    }
    if (out == NULL && out_cap > 0) {
        return ST_INVALID_VALUE;
    }
    status = open_key(hive, subkey, subkey_len, KEY_QUERY_VALUE, 0, &key,
                      &owned);
    if (status != ST_OK) {
        return status;
    }
    wide_name = utf8_to_wide(name, name_len);
    if (wide_name == NULL) {
        close_key(key, owned);
        return ST_INVALID_VALUE;
    }
    /* Query with a growing buffer. Starting from a non-NULL buffer (not
     * a size query) closes the TOCTOU hole where a value that grows
     * from empty would otherwise leave `data` NULL while Win32 reports
     * success; ERROR_MORE_DATA retries by regrowing to at least the
     * reported size (bounded by the 16 MiB cap), so a value changed
     * concurrently is re-read rather than failing or crashing. */
    data = (uint8_t *)malloc(data_cap);
    if (data == NULL) {
        free(wide_name);
        close_key(key, owned);
        return -(int32_t)ERROR_OUTOFMEMORY;
    }
    for (attempt = 0; attempt < 20 && !done; attempt++) {
        DWORD need = (DWORD)data_cap;
        DWORD type2 = 0;
        LSTATUS err = RegQueryValueExW(key, wide_name, NULL, &type2, data,
                                       &need);
        if (err == ERROR_MORE_DATA) {
            size_t grown_cap = data_cap;
            uint8_t *grown;
            if ((size_t)need > (size_t)MAX_DATA_BYTES) {
                free(data);
                free(wide_name);
                close_key(key, owned);
                return ST_INVALID_VALUE;
            }
            if ((size_t)need > grown_cap) {
                grown_cap = (size_t)need;
            }
            if (grown_cap <= data_cap) {
                grown_cap = data_cap * 2;
            }
            if (grown_cap > (size_t)MAX_DATA_BYTES) {
                grown_cap = (size_t)MAX_DATA_BYTES;
            }
            if (grown_cap <= data_cap) {
                free(data);
                free(wide_name);
                close_key(key, owned);
                return map_error(err);
            }
            grown = (uint8_t *)realloc(data, grown_cap);
            if (grown == NULL) {
                free(data);
                free(wide_name);
                close_key(key, owned);
                return -(int32_t)ERROR_OUTOFMEMORY;
            }
            data = grown;
            data_cap = grown_cap;
            continue;
        }
        if (err != ERROR_SUCCESS) {
            free(data);
            free(wide_name);
            close_key(key, owned);
            return map_error(err);
        }
        if (need > 0 && data == NULL) {
            free(wide_name);
            close_key(key, owned);
            return ST_INVALID_VALUE;
        }
        reg_type = type2;
        data_size = (size_t)need;
        done = 1;
    }
    free(wide_name);
    close_key(key, owned);
    if (!done) {
        free(data);
        return map_error(ERROR_MORE_DATA);
    }
    brc = build_payload(reg_type, data, data_size, &payload, &vt);
    free(data);
    if (brc == 1) {
        free(payload.data);
        return ST_TYPE_MISMATCH;
    }
    if (brc == -2) {
        free(payload.data);
        return ST_INVALID_VALUE;
    }
    if (brc != 0) {
        free(payload.data);
        return -(int32_t)ERROR_OUTOFMEMORY;
    }
    writer_init(&w, out, out_cap);
    wr_u32(&w, 0);
    wr_u32(&w, vt);
    wr_field_bytes(&w, payload.data, payload.len);
    free(payload.data);
    return finish_pack(&w);
}

int32_t blood_win_reg_set(int32_t hive_idx, const uint8_t *subkey,
                          size_t subkey_len, const uint8_t *name,
                          size_t name_len, int32_t value_type,
                          const uint8_t *payload, size_t payload_len) {
    HKEY hive = hive_from_index(hive_idx);
    HKEY key = NULL;
    int owned = 0;
    int32_t status;
    wchar_t *wide_name = NULL;
    DWORD reg_type = 0;
    uint8_t *data = NULL;
    size_t data_len = 0;
    LSTATUS err;
    int32_t result = ST_OK;

    if (hive == NULL || null_or_nul(subkey, subkey_len)) {
        return ST_INVALID_KEY;
    }
    if (null_or_nul(name, name_len)) {
        return ST_INVALID_VALUE;
    }
    if (value_type < (int32_t)VT_SZ || value_type > (int32_t)VT_MULTI_SZ) {
        return ST_INVALID_VALUE;
    }
    if (payload_len > 0 && payload == NULL) {
        return ST_INVALID_VALUE;
    }
    if (payload_len > (size_t)MAX_DATA_BYTES) {
        return ST_INVALID_VALUE;
    }
    if ((value_type == (int32_t)VT_DWORD && payload_len != 4) ||
        (value_type == (int32_t)VT_QWORD && payload_len != 8)) {
        return ST_INVALID_VALUE;
    }

    /* Decode the payload blob into the BYTE buffer RegSetValueExW wants. */
    switch (value_type) {
    case (int32_t)VT_SZ:
    case (int32_t)VT_EXPAND_SZ: {
        wchar_t *wide;
        if (has_nul(payload, payload_len)) {
            return ST_INVALID_VALUE;
        }
        wide = utf8_to_wide(payload, payload_len);
        if (wide == NULL) {
            return ST_INVALID_VALUE;
        }
        reg_type = value_type == (int32_t)VT_SZ ? REG_SZ : REG_EXPAND_SZ;
        data_len = (wcslen(wide) + 1) * sizeof(wchar_t);
        data = (uint8_t *)wide;
        break;
    }
    case (int32_t)VT_DWORD:
        reg_type = REG_DWORD;
        data_len = payload_len;
        data = (uint8_t *)malloc(payload_len);
        if (data == NULL) {
            return -(int32_t)ERROR_OUTOFMEMORY;
        }
        memcpy(data, payload, payload_len);
        break;
    case (int32_t)VT_QWORD:
        reg_type = REG_QWORD;
        data_len = payload_len;
        data = (uint8_t *)malloc(payload_len);
        if (data == NULL) {
            return -(int32_t)ERROR_OUTOFMEMORY;
        }
        memcpy(data, payload, payload_len);
        break;
    case (int32_t)VT_BINARY:
        reg_type = REG_BINARY;
        data_len = payload_len;
        data = NULL;
        if (payload_len > 0) {
            data = (uint8_t *)malloc(payload_len);
            if (data == NULL) {
                return -(int32_t)ERROR_OUTOFMEMORY;
            }
            memcpy(data, payload, payload_len);
        }
        break;
    case (int32_t)VT_MULTI_SZ: {
        size_t at = 0;
        uint32_t count;
        uint32_t i;
        blob_t built;
        if (payload_len < 4) {
            return ST_INVALID_VALUE;
        }
        count = (uint32_t)payload[0] | ((uint32_t)payload[1] << 8) |
                ((uint32_t)payload[2] << 16) | ((uint32_t)payload[3] << 24);
        if (count > MAX_ENTRIES) {
            return ST_INVALID_VALUE;
        }
        at = 4;
        blob_init(&built);
        for (i = 0; i < count; i++) {
            uint32_t flen;
            wchar_t *wide;
            if (at > payload_len || payload_len - at < 4) {
                free(built.data);
                return ST_INVALID_VALUE;
            }
            flen = (uint32_t)payload[at] | ((uint32_t)payload[at + 1] << 8) |
                   ((uint32_t)payload[at + 2] << 16) |
                   ((uint32_t)payload[at + 3] << 24);
            at += 4;
            if ((size_t)flen > payload_len - at) {
                free(built.data);
                return ST_INVALID_VALUE;
            }
            /* An empty element would become an early list terminator on
             * Windows, silently truncating the stored list. */
            if (flen == 0) {
                free(built.data);
                return ST_INVALID_VALUE;
            }
            if (has_nul(payload + at, flen)) {
                free(built.data);
                return ST_INVALID_VALUE;
            }
            wide = utf8_to_wide(payload + at, flen);
            if (wide == NULL) {
                free(built.data);
                return ST_INVALID_VALUE;
            }
            blob_put(&built, wide, (wcslen(wide) + 1) * sizeof(wchar_t));
            free(wide);
            if (built.oom || built.invalid) {
                int32_t rc = built.oom ? -(int32_t)ERROR_OUTOFMEMORY
                                       : ST_INVALID_VALUE;
                free(built.data);
                return rc;
            }
            at += flen;
        }
        if (at != payload_len) {
            free(built.data);
            return ST_INVALID_VALUE;
        }
        /* Terminating extra NUL (an empty string). */
        {
            wchar_t empty = L'\0';
            blob_put(&built, &empty, sizeof(wchar_t));
        }
        if (built.oom || built.invalid) {
            int32_t rc = built.oom ? -(int32_t)ERROR_OUTOFMEMORY
                                   : ST_INVALID_VALUE;
            free(built.data);
            return rc;
        }
        reg_type = REG_MULTI_SZ;
        data = built.data;
        data_len = built.len;
        break;
    }
    default:
        return ST_INVALID_VALUE;
    }

    if (data_len > (size_t)MAXDWORD) {
        free(data);
        return ST_INVALID_VALUE;
    }
    status = open_key(hive, subkey, subkey_len,
                      (REGSAM)(KEY_SET_VALUE | KEY_QUERY_VALUE), 1, &key,
                      &owned);
    if (status != ST_OK) {
        free(data);
        return status;
    }
    wide_name = utf8_to_wide(name, name_len);
    if (wide_name == NULL) {
        free(data);
        close_key(key, owned);
        return ST_INVALID_VALUE;
    }
    err = RegSetValueExW(key, wide_name, 0, reg_type, data,
                         (DWORD)data_len);
    free(wide_name);
    free(data);
    close_key(key, owned);
    if (err != ERROR_SUCCESS) {
        result = map_error(err);
    }
    return result;
}

int32_t blood_win_reg_delete_value(int32_t hive_idx, const uint8_t *subkey,
                                   size_t subkey_len, const uint8_t *name,
                                   size_t name_len) {
    HKEY hive = hive_from_index(hive_idx);
    HKEY key = NULL;
    wchar_t *wide_name;
    int owned = 0;
    int32_t status;
    LSTATUS err;

    if (hive == NULL || null_or_nul(subkey, subkey_len)) {
        return ST_INVALID_KEY;
    }
    if (null_or_nul(name, name_len)) {
        return ST_INVALID_VALUE;
    }
    status = open_key(hive, subkey, subkey_len, KEY_SET_VALUE, 0, &key,
                      &owned);
    if (status != ST_OK) {
        return status;
    }
    wide_name = utf8_to_wide(name, name_len);
    if (wide_name == NULL) {
        close_key(key, owned);
        return ST_INVALID_VALUE;
    }
    err = RegDeleteValueW(key, wide_name);
    free(wide_name);
    close_key(key, owned);
    if (err != ERROR_SUCCESS) {
        if (err == ERROR_FILE_NOT_FOUND) {
            return ST_NOT_FOUND;
        }
        return map_error(err);
    }
    return ST_OK;
}

int32_t blood_win_reg_delete_tree(int32_t hive_idx, const uint8_t *subkey,
                                  size_t subkey_len) {
    HKEY hive = hive_from_index(hive_idx);
    wchar_t *wide;
    LSTATUS err;

    if (hive == NULL || subkey_len == 0 || null_or_nul(subkey, subkey_len)) {
        return ST_INVALID_KEY;
    }
    wide = utf8_to_wide(subkey, subkey_len);
    if (wide == NULL) {
        return ST_INVALID_KEY;
    }
    err = RegDeleteTreeW(hive, wide);
    free(wide);
    if (err != ERROR_SUCCESS) {
        return map_error(err);
    }
    return ST_OK;
}

int32_t blood_win_reg_list_subkeys(int32_t hive_idx, const uint8_t *subkey,
                                   size_t subkey_len, uint8_t *out,
                                   size_t out_cap) {
    HKEY hive = hive_from_index(hive_idx);
    HKEY key = NULL;
    int owned = 0;
    int32_t status;
    writer_t w;
    DWORD index = 0;
    uint32_t entries = 0;
    size_t name_cap = 256;
    wchar_t *name_buf = NULL;

    if (hive == NULL || null_or_nul(subkey, subkey_len)) {
        return ST_INVALID_KEY;
    }
    if (out == NULL && out_cap > 0) {
        return ST_INVALID_VALUE;
    }
    status = open_key(hive, subkey, subkey_len, KEY_ENUMERATE_SUB_KEYS, 0,
                      &key, &owned);
    if (status != ST_OK) {
        return status;
    }
    name_buf = (wchar_t *)malloc(name_cap * sizeof(wchar_t));
    if (name_buf == NULL) {
        close_key(key, owned);
        return -(int32_t)ERROR_OUTOFMEMORY;
    }
    writer_init(&w, out, out_cap);
    wr_u32(&w, 0);
    wr_u32(&w, 0); /* count placeholder, back-filled below */
    for (;;) {
        DWORD name_chars = (DWORD)name_cap;
        FILETIME ft;
        LSTATUS err = RegEnumKeyExW(key, index, name_buf, &name_chars, NULL,
                                    NULL, NULL, &ft);
        if (err == ERROR_NO_MORE_ITEMS) {
            break;
        }
        if (err == ERROR_MORE_DATA) {
            size_t grown_cap;
            wchar_t *grown;
            if ((size_t)name_chars > (size_t)MAX_NAME_CHARS) {
                free(name_buf);
                close_key(key, owned);
                return ST_INVALID_VALUE;
            }
            grown_cap = name_cap * 2;
            if ((size_t)name_chars + 1 > grown_cap) {
                grown_cap = (size_t)name_chars + 1;
            }
            if (grown_cap > (size_t)MAX_NAME_CHARS) {
                grown_cap = (size_t)MAX_NAME_CHARS;
            }
            if (grown_cap <= name_cap) {
                free(name_buf);
                close_key(key, owned);
                return ST_INVALID_VALUE;
            }
            grown = (wchar_t *)realloc(name_buf,
                                       grown_cap * sizeof(wchar_t));
            if (grown == NULL) {
                free(name_buf);
                close_key(key, owned);
                return -(int32_t)ERROR_OUTOFMEMORY;
            }
            name_buf = grown;
            name_cap = grown_cap;
            continue;
        }
        if (err != ERROR_SUCCESS) {
            free(name_buf);
            close_key(key, owned);
            return map_error(err);
        }
        if (entries >= MAX_ENTRIES) {
            free(name_buf);
            close_key(key, owned);
            return ST_INVALID_VALUE;
        }
        wr_field_wide_seg(&w, name_buf, (size_t)name_chars);
        if (w.error != ST_OK || w.size_overflow) {
            break;
        }
        entries += 1;
        index += 1;
    }
    free(name_buf);
    close_key(key, owned);
    writer_backfill_count(&w, entries);
    return finish_pack(&w);
}

int32_t blood_win_reg_list_values(int32_t hive_idx, const uint8_t *subkey,
                                  size_t subkey_len, uint8_t *out,
                                  size_t out_cap) {
    HKEY hive = hive_from_index(hive_idx);
    HKEY key = NULL;
    int owned = 0;
    int32_t status;
    writer_t w;
    DWORD index = 0;
    uint32_t entries = 0;
    size_t name_cap = 256;
    wchar_t *name_buf = NULL;
    size_t data_cap = 256;
    uint8_t *data = NULL;

    if (hive == NULL || null_or_nul(subkey, subkey_len)) {
        return ST_INVALID_KEY;
    }
    if (out == NULL && out_cap > 0) {
        return ST_INVALID_VALUE;
    }
    status = open_key(hive, subkey, subkey_len, KEY_QUERY_VALUE, 0, &key,
                      &owned);
    if (status != ST_OK) {
        return status;
    }
    /* One name buffer and one data buffer, grown as needed and reused
     * for every value (values can be up to the 16 MiB cap; names up to
     * 32768 code units here, past Win32's 16383 value-name limit). */
    name_buf = (wchar_t *)malloc(name_cap * sizeof(wchar_t));
    data = (uint8_t *)malloc(data_cap);
    if (name_buf == NULL || data == NULL) {
        free(name_buf);
        free(data);
        close_key(key, owned);
        return -(int32_t)ERROR_OUTOFMEMORY;
    }
    writer_init(&w, out, out_cap);
    wr_u32(&w, 0);
    wr_u32(&w, 0); /* count placeholder */
    for (;;) {
        DWORD name_chars = 0;
        DWORD reg_type = 0;
        DWORD data_size = 0;
        LSTATUS err = ERROR_SUCCESS;
        blob_t payload;
        uint32_t vt = 0;
        int brc;
        int attempt;

        for (attempt = 0; attempt < 20; attempt++) {
            name_chars = (DWORD)name_cap;
            data_size = (DWORD)data_cap;
            reg_type = 0;
            err = RegEnumValueW(key, index, name_buf, &name_chars, NULL,
                                &reg_type, data, &data_size);
            if (err != ERROR_MORE_DATA) {
                break;
            }
            {
                int grew = 0;
                if ((size_t)name_chars >= name_cap) {
                    size_t grown_cap;
                    wchar_t *grown;
                    if ((size_t)name_chars > (size_t)MAX_NAME_CHARS) {
                        free(name_buf);
                        free(data);
                        close_key(key, owned);
                        return ST_INVALID_VALUE;
                    }
                    grown_cap = name_cap * 2;
                    if ((size_t)name_chars + 1 > grown_cap) {
                        grown_cap = (size_t)name_chars + 1;
                    }
                    if (grown_cap > (size_t)MAX_NAME_CHARS) {
                        grown_cap = (size_t)MAX_NAME_CHARS;
                    }
                    if (grown_cap > name_cap) {
                        grown = (wchar_t *)realloc(
                            name_buf, grown_cap * sizeof(wchar_t));
                        if (grown == NULL) {
                            free(name_buf);
                            free(data);
                            close_key(key, owned);
                            return -(int32_t)ERROR_OUTOFMEMORY;
                        }
                        name_buf = grown;
                        name_cap = grown_cap;
                        grew = 1;
                    }
                }
                if ((size_t)data_size > data_cap) {
                    size_t grown_cap = (size_t)data_size;
                    uint8_t *grown;
                    if (grown_cap > (size_t)MAX_DATA_BYTES) {
                        free(name_buf);
                        free(data);
                        close_key(key, owned);
                        return ST_INVALID_VALUE;
                    }
                    if (grown_cap > data_cap) {
                        grown = (uint8_t *)realloc(data, grown_cap);
                        if (grown == NULL) {
                            free(name_buf);
                            free(data);
                            close_key(key, owned);
                            return -(int32_t)ERROR_OUTOFMEMORY;
                        }
                        data = grown;
                        data_cap = grown_cap;
                        grew = 1;
                    }
                }
                if (!grew) {
                    free(name_buf);
                    free(data);
                    close_key(key, owned);
                    return map_error(err);
                }
            }
        }
        if (err == ERROR_NO_MORE_ITEMS) {
            break;
        }
        if (err != ERROR_SUCCESS) {
            free(name_buf);
            free(data);
            close_key(key, owned);
            return map_error(err);
        }
        if (entries >= MAX_ENTRIES) {
            free(name_buf);
            free(data);
            close_key(key, owned);
            return ST_INVALID_VALUE;
        }
        brc = build_payload(reg_type, data, (size_t)data_size, &payload,
                            &vt);
        if (brc == 1) {
            /* Unrepresented REG_* type (including REG_NONE): list it
             * losslessly as Binary raw bytes instead of aborting the
             * whole listing. A single get_value stays strict. */
            if ((size_t)data_size > (size_t)MAX_DATA_BYTES ||
                ((size_t)data_size > 0 && data == NULL)) {
                free(payload.data);
                free(name_buf);
                free(data);
                close_key(key, owned);
                return ST_INVALID_VALUE;
            }
            vt = VT_BINARY;
            blob_put(&payload, data, (size_t)data_size);
            if (payload.oom) {
                free(payload.data);
                free(name_buf);
                free(data);
                close_key(key, owned);
                return -(int32_t)ERROR_OUTOFMEMORY;
            }
            if (payload.invalid) {
                free(payload.data);
                free(name_buf);
                free(data);
                close_key(key, owned);
                return ST_INVALID_VALUE;
            }
            brc = 0;
        }
        if (brc == -2) {
            free(payload.data);
            free(name_buf);
            free(data);
            close_key(key, owned);
            return ST_INVALID_VALUE;
        }
        if (brc != 0) {
            free(payload.data);
            free(name_buf);
            free(data);
            close_key(key, owned);
            return -(int32_t)ERROR_OUTOFMEMORY;
        }
        wr_field_wide_seg(&w, name_buf, (size_t)name_chars);
        wr_u32(&w, vt);
        wr_field_bytes(&w, payload.data, payload.len);
        free(payload.data);
        if (w.error != ST_OK || w.size_overflow) {
            break;
        }
        entries += 1;
        index += 1;
    }
    free(name_buf);
    free(data);
    close_key(key, owned);
    writer_backfill_count(&w, entries);
    return finish_pack(&w);
}
