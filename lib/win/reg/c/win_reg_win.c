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
 * negative = -(Win32 error code) for RegError.SystemError.
 */
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0600
#endif
#include <windows.h>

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

static int32_t map_error(DWORD err) {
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
        return -(int32_t)err;
    }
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

/* Wide string segment -> UTF-8 bytes appended as a length-prefixed field. */
static void wr_field_wide_seg(writer_t *w, const wchar_t *text, size_t chars) {
    int needed;
    char *tmp;
    if (text == NULL || chars == 0) {
        wr_field_bytes(w, "", 0);
        return;
    }
    needed = WideCharToMultiByte(CP_UTF8, 0, text, (int)chars, NULL, 0, NULL, NULL);
    if (needed <= 0) {
        wr_field_bytes(w, "", 0);
        return;
    }
    tmp = (char *)malloc((size_t)needed);
    if (tmp == NULL) {
        wr_field_bytes(w, "", 0);
        return;
    }
    if (WideCharToMultiByte(CP_UTF8, 0, text, (int)chars, tmp, needed, NULL,
                            NULL) <= 0) {
        free(tmp);
        wr_field_bytes(w, "", 0);
        return;
    }
    wr_field_bytes(w, tmp, (size_t)needed);
    free(tmp);
}

static void wr_field_wide(writer_t *w, const wchar_t *text) {
    if (text == NULL) {
        wr_field_bytes(w, "", 0);
        return;
    }
    wr_field_wide_seg(w, text, wcslen(text));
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
    if (w->cap >= 4) {
        uint32_t total = (uint32_t)w->pos;
        w->buf[0] = (uint8_t)(total & 0xffu);
        w->buf[1] = (uint8_t)((total >> 8) & 0xffu);
        w->buf[2] = (uint8_t)((total >> 16) & 0xffu);
        w->buf[3] = (uint8_t)((total >> 24) & 0xffu);
    }
    return ST_OK;
}

/* --- growable byte buffer for payload blobs ---------------------------- */

typedef struct {
    uint8_t *data;
    size_t len;
    size_t cap;
    int oom;
} blob_t;

static void blob_put(blob_t *b, const void *src, size_t n) {
    uint8_t *grown;
    size_t need;
    if (b->oom || n == 0) {
        return;
    }
    need = b->len + n;
    if (need > b->cap) {
        size_t ncap = b->cap == 0 ? 64 : b->cap * 2;
        while (ncap < need) {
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

static void blob_field_wide_seg(blob_t *b, const wchar_t *text, size_t chars) {
    int needed;
    char *tmp;
    if (text == NULL || chars == 0) {
        blob_u32(b, 0);
        return;
    }
    needed = WideCharToMultiByte(CP_UTF8, 0, text, (int)chars, NULL, 0, NULL, NULL);
    if (needed <= 0) {
        blob_u32(b, 0);
        return;
    }
    tmp = (char *)malloc((size_t)needed);
    if (tmp == NULL) {
        b->oom = 1;
        return;
    }
    if (WideCharToMultiByte(CP_UTF8, 0, text, (int)chars, tmp, needed, NULL,
                            NULL) <= 0) {
        free(tmp);
        blob_u32(b, 0);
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
 * -1 on allocation failure, VT type mismatch marker via *vt (0 = unknown). */
static int build_payload(DWORD reg_type, const uint8_t *data, size_t size,
                         blob_t *out, uint32_t *vt) {
    out->data = NULL;
    out->len = 0;
    out->cap = 0;
    out->oom = 0;
    *vt = vt_of(reg_type);
    if (*vt == 0) {
        return 1;
    }
    switch (reg_type) {
    case REG_SZ:
    case REG_EXPAND_SZ: {
        size_t chars = size / sizeof(wchar_t);
        const wchar_t *text = (const wchar_t *)data;
        int needed;
        char *tmp;
        if (chars > 0 && text[chars - 1] == L'\0') {
            chars -= 1;
        }
        if (chars == 0) {
            return 0;
        }
        needed = WideCharToMultiByte(CP_UTF8, 0, text, (int)chars, NULL, 0, NULL, NULL);
        if (needed <= 0) {
            return 0;
        }
        tmp = (char *)malloc((size_t)needed);
        if (tmp == NULL) {
            return -1;
        }
        if (WideCharToMultiByte(CP_UTF8, 0, text, (int)chars, tmp, needed, NULL,
                                NULL) > 0) {
            blob_put(out, tmp, (size_t)needed);
        }
        free(tmp);
        break;
    }
    case REG_DWORD: {
        DWORD v = 0;
        if (size >= sizeof(DWORD) && data != NULL) {
            memcpy(&v, data, sizeof(DWORD));
        }
        blob_put(out, &v, sizeof(DWORD));
        break;
    }
    case REG_QWORD: {
        ULONGLONG v = 0;
        if (size >= sizeof(ULONGLONG) && data != NULL) {
            memcpy(&v, data, sizeof(ULONGLONG));
        }
        blob_put(out, &v, sizeof(ULONGLONG));
        break;
    }
    case REG_BINARY:
        if (size > 0 && data != NULL) {
            blob_put(out, data, size);
        }
        break;
    case REG_MULTI_SZ: {
        size_t chars = size / sizeof(wchar_t);
        const wchar_t *text = (const wchar_t *)data;
        size_t start = 0;
        size_t i;
        uint32_t count = 0;
        blob_t body;
        body.data = NULL;
        body.len = 0;
        body.cap = 0;
        body.oom = 0;
        for (i = 0; i < chars; i++) {
            if (text[i] == L'\0') {
                if (i > start) {
                    blob_field_wide_seg(&body, text + start, i - start);
                    count += 1;
                }
                start = i + 1;
            }
        }
        if (body.oom) {
            free(body.data);
            return -1;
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
    return out->oom ? -1 : 0;
}

/* --- key open helpers -------------------------------------------------- */

/* Open `subkey` under `hive`. When len==0 the hive root itself is used
 * (not owned). When `create` is set, missing keys (and parents) are
 * created. Returns a status code; on ST_OK *out is set and *owned says
 * whether to RegCloseKey it. */
static int32_t open_key(HKEY hive, const uint8_t *subkey, size_t subkey_len,
                        int write, int create, HKEY *out, int *owned) {
    wchar_t *wide;
    DWORD access = write ? (KEY_SET_VALUE | KEY_QUERY_VALUE) : KEY_QUERY_VALUE;
    *out = hive;
    *owned = 0;
    if (subkey_len == 0) {
        return ST_OK;
    }
    if (subkey == NULL || has_nul(subkey, subkey_len)) {
        return ST_INVALID_KEY;
    }
    wide = utf8_to_wide(subkey, subkey_len);
    if (wide == NULL) {
        return ST_INVALID_KEY;
    }
    if (create) {
        DWORD disposition = 0;
        DWORD err = RegCreateKeyExW(hive, wide, 0, NULL,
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
        DWORD err = RegOpenKeyExW(hive, wide, 0, access, out);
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

/* NULL with len>0 is invalid; NULL with len 0 is fine. */
static int hash_nul_helper(const uint8_t *bytes, size_t len) {
    if (bytes == NULL) {
        return len > 0;
    }
    return has_nul(bytes, len);
}

/* --- entry points ------------------------------------------------------ */

int32_t blood_win_reg_available(void) { return 1; }

int32_t blood_win_reg_get(int32_t hive_idx, const uint8_t *subkey,
                          size_t subkey_len, const uint8_t *name,
                          size_t name_len, uint8_t *out, size_t out_cap) {
    HKEY hive = hive_from_index(hive_idx);
    HKEY key = NULL;
    wchar_t *wide_name;
    int owned = 0;
    int32_t status;
    DWORD reg_type = 0;
    DWORD size = 0;
    DWORD err;
    uint8_t *data = NULL;
    blob_t payload;
    uint32_t vt = 0;
    int brc;
    writer_t w;

    if (hive == NULL || hash_nul_helper(subkey, subkey_len) ||
        hash_nul_helper(name, name_len)) {
        return ST_INVALID_KEY;
    }
    status = open_key(hive, subkey, subkey_len, 0, 0, &key, &owned);
    if (status != ST_OK) {
        return status;
    }
    wide_name = utf8_to_wide(name, name_len);
    if (wide_name == NULL) {
        close_key(key, owned);
        return ST_INVALID_VALUE;
    }
    err = RegQueryValueExW(key, wide_name, NULL, &reg_type, NULL, &size);
    if (err != ERROR_SUCCESS) {
        free(wide_name);
        close_key(key, owned);
        return map_error(err);
    }
    free(wide_name);
    if (size > 0) {
        data = (uint8_t *)malloc(size);
        if (data == NULL) {
            close_key(key, owned);
            return -(int32_t)ERROR_OUTOFMEMORY;
        }
    }
    wide_name = utf8_to_wide(name, name_len);
    if (wide_name == NULL) {
        free(data);
        close_key(key, owned);
        return ST_INVALID_VALUE;
    }
    {
        DWORD size2 = size;
        DWORD type2 = 0;
        err = RegQueryValueExW(key, wide_name, NULL, &type2, data, &size2);
        free(wide_name);
        close_key(key, owned);
        if (err != ERROR_SUCCESS) {
            free(data);
            return map_error(err);
        }
        reg_type = type2;
        size = size2;
    }
    brc = build_payload(reg_type, data, size, &payload, &vt);
    free(data);
    if (brc == 1) {
        free(payload.data);
        return ST_TYPE_MISMATCH;
    }
    if (brc != 0) {
        free(payload.data);
        return -(int32_t)ERROR_OUTOFMEMORY;
    }
    w.buf = out;
    w.cap = out_cap;
    w.pos = 0;
    w.overflow = 0;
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
    DWORD err;
    int32_t result = ST_OK;

    if (hive == NULL || hash_nul_helper(subkey, subkey_len) ||
        hash_nul_helper(name, name_len)) {
        return ST_INVALID_KEY;
    }
    if (value_type < (int32_t)VT_SZ || value_type > (int32_t)VT_MULTI_SZ) {
        return ST_INVALID_VALUE;
    }
    if (payload_len > 0 && payload == NULL) {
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
        wchar_t *wide = utf8_to_wide(payload, payload_len);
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
        data = (uint8_t *)malloc(payload_len > 0 ? payload_len : 1);
        if (data == NULL) {
            return -(int32_t)ERROR_OUTOFMEMORY;
        }
        if (payload_len > 0) {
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
        at = 4;
        built.data = NULL;
        built.len = 0;
        built.cap = 0;
        built.oom = 0;
        for (i = 0; i < count; i++) {
            uint32_t flen;
            wchar_t *wide;
            if (at + 4 > payload_len) {
                free(built.data);
                return ST_INVALID_VALUE;
            }
            flen = (uint32_t)payload[at] | ((uint32_t)payload[at + 1] << 8) |
                   ((uint32_t)payload[at + 2] << 16) |
                   ((uint32_t)payload[at + 3] << 24);
            at += 4;
            if (at + flen > payload_len) {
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
            at += flen;
        }
        if (built.oom) {
            free(built.data);
            return -(int32_t)ERROR_OUTOFMEMORY;
        }
        /* Terminating extra NUL (an empty string). */
        {
            wchar_t empty = L'\0';
            blob_put(&built, &empty, sizeof(wchar_t));
        }
        if (built.oom) {
            free(built.data);
            return -(int32_t)ERROR_OUTOFMEMORY;
        }
        reg_type = REG_MULTI_SZ;
        data = built.data;
        data_len = built.len;
        break;
    }
    default:
        return ST_INVALID_VALUE;
    }

    status = open_key(hive, subkey, subkey_len, 1, 1, &key, &owned);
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
    DWORD err;

    if (hive == NULL || hash_nul_helper(subkey, subkey_len) ||
        hash_nul_helper(name, name_len)) {
        return ST_INVALID_KEY;
    }
    status = open_key(hive, subkey, subkey_len, 1, 0, &key, &owned);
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
    DWORD err;

    if (hive == NULL || subkey_len == 0 ||
        hash_nul_helper(subkey, subkey_len)) {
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

    if (hive == NULL || hash_nul_helper(subkey, subkey_len)) {
        return ST_INVALID_KEY;
    }
    status = open_key(hive, subkey, subkey_len, 0, 0, &key, &owned);
    if (status != ST_OK) {
        return status;
    }
    w.buf = out;
    w.cap = out_cap;
    w.pos = 0;
    w.overflow = 0;
    wr_u32(&w, 0);
    wr_u32(&w, 0); /* count placeholder, back-filled below */
    for (;;) {
        wchar_t name_buf[1024];
        DWORD name_chars = (DWORD)(sizeof(name_buf) / sizeof(name_buf[0]));
        FILETIME ft;
        DWORD err = RegEnumKeyExW(key, index, name_buf, &name_chars, NULL,
                                  NULL, NULL, &ft);
        if (err == ERROR_NO_MORE_ITEMS) {
            break;
        }
        if (err != ERROR_SUCCESS) {
            close_key(key, owned);
            if (err == ERROR_MORE_DATA) {
                return -(int32_t)err;
            }
            return map_error(err);
        }
        wr_field_wide_seg(&w, name_buf, name_chars);
        /* Bump the count placeholder at offset 4. */
        if (w.cap >= 8 && !w.overflow) {
            uint32_t count = (uint32_t)w.buf[4] |
                             ((uint32_t)w.buf[5] << 8) |
                             ((uint32_t)w.buf[6] << 16) |
                             ((uint32_t)w.buf[7] << 24);
            count += 1;
            w.buf[4] = (uint8_t)(count & 0xffu);
            w.buf[5] = (uint8_t)((count >> 8) & 0xffu);
            w.buf[6] = (uint8_t)((count >> 16) & 0xffu);
            w.buf[7] = (uint8_t)((count >> 24) & 0xffu);
        }
        index += 1;
    }
    close_key(key, owned);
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

    if (hive == NULL || hash_nul_helper(subkey, subkey_len)) {
        return ST_INVALID_KEY;
    }
    status = open_key(hive, subkey, subkey_len, 0, 0, &key, &owned);
    if (status != ST_OK) {
        return status;
    }
    w.buf = out;
    w.cap = out_cap;
    w.pos = 0;
    w.overflow = 0;
    wr_u32(&w, 0);
    wr_u32(&w, 0); /* count placeholder */
    for (;;) {
        wchar_t name_buf[1024];
        DWORD name_chars = (DWORD)(sizeof(name_buf) / sizeof(name_buf[0]));
        DWORD reg_type = 0;
        DWORD data_size = 0;
        DWORD err;
        uint8_t *data = NULL;
        blob_t payload;
        uint32_t vt = 0;
        int brc;
        int attempt;

        /* Enum gives name, type and the data size; retry with a bigger
         * data buffer when the caller-sized one is too small. */
        data_size = 65536;
        data = (uint8_t *)malloc(data_size);
        if (data == NULL) {
            close_key(key, owned);
            return -(int32_t)ERROR_OUTOFMEMORY;
        }
        err = ERROR_SUCCESS;
        for (attempt = 0; attempt < 4; attempt++) {
            DWORD name_chars2 = (DWORD)(sizeof(name_buf) / sizeof(name_buf[0]));
            DWORD size2 = data_size;
            reg_type = 0;
            err = RegEnumValueW(key, index, name_buf, &name_chars2, NULL,
                                &reg_type, data, &size2);
            if (err == ERROR_MORE_DATA) {
                uint8_t *grown;
                name_chars = name_chars2;
                data_size = size2;
                if (data_size > 32u * 1024u * 1024u) {
                    break;
                }
                grown = (uint8_t *)realloc(data, data_size > 0 ? data_size : 1);
                if (grown == NULL) {
                    free(data);
                    close_key(key, owned);
                    return -(int32_t)ERROR_OUTOFMEMORY;
                }
                data = grown;
                continue;
            }
            name_chars = name_chars2;
            data_size = size2;
            break;
        }
        if (err == ERROR_NO_MORE_ITEMS) {
            free(data);
            break;
        }
        if (err != ERROR_SUCCESS) {
            free(data);
            close_key(key, owned);
            return map_error(err);
        }
        brc = build_payload(reg_type, data, data_size, &payload, &vt);
        free(data);
        if (brc == 1) {
            free(payload.data);
            close_key(key, owned);
            return ST_TYPE_MISMATCH;
        }
        if (brc != 0) {
            free(payload.data);
            close_key(key, owned);
            return -(int32_t)ERROR_OUTOFMEMORY;
        }
        wr_field_wide_seg(&w, name_buf, name_chars);
        wr_u32(&w, vt);
        wr_field_bytes(&w, payload.data, payload.len);
        free(payload.data);
        if (w.cap >= 8 && !w.overflow) {
            uint32_t count = (uint32_t)w.buf[4] |
                             ((uint32_t)w.buf[5] << 8) |
                             ((uint32_t)w.buf[6] << 16) |
                             ((uint32_t)w.buf[7] << 24);
            count += 1;
            w.buf[4] = (uint8_t)(count & 0xffu);
            w.buf[5] = (uint8_t)((count >> 8) & 0xffu);
            w.buf[6] = (uint8_t)((count >> 16) & 0xffu);
            w.buf[7] = (uint8_t)((count >> 24) & 0xffu);
        }
        index += 1;
    }
    close_key(key, owned);
    return finish_pack(&w);
}
