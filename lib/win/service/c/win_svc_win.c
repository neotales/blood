/* win_svc: Windows Service Control Manager (advapi32) backend.
 *
 * Blood passes UTF-8 byte slices; this shim converts to UTF-16 (`W` APIs)
 * and packs results back into a caller-owned byte buffer:
 *
 *   query:  u32 total_len | u32 state | u32 pid |
 *           field(name) field(display_name)
 *   list:   u32 total_len | u32 count |
 *           per entry: u32 state | u32 pid | field(name) field(display_name)
 *
 * where field(x) is `u32 len | len raw bytes` (UTF-8 text). All integers
 * are little-endian.
 *
 * If the output buffer is too small the shim returns status 7 and stores
 * the required total length in the first four bytes, so Blood can retry
 * with a right-sized buffer.
 *
 * Status codes: 0 ok, 1 unsupported, 2 not found, 3 already exists,
 * 4 access denied, 5 invalid state, 6 invalid name, 7 buffer too small,
 * negative = -(Win32 error code) for ServiceError.SystemError. Win32
 * codes that are 0 or do not fit a positive i32 magnitude saturate to
 * -INT32_MAX (Blood maps that to SystemError(2147483647)) so they can
 * never collide with the positive sentinels 1..7 or report success.
 *
 * Service names, binary paths, and account names are never copied into a
 * diagnostic; error paths return only the numeric status.
 */
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0600
#endif
#include <windows.h>
#include <winsvc.h>

#include <limits.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#ifndef WC_ERR_INVALID_CHARS
#define WC_ERR_INVALID_CHARS 0x80
#endif

#define ST_OK 0
#define ST_UNSUPPORTED 1
#define ST_NOT_FOUND 2
#define ST_ALREADY_EXISTS 3
#define ST_ACCESS_DENIED 4
#define ST_INVALID_STATE 5
#define ST_INVALID_NAME 6
#define ST_BUFFER_TOO_SMALL 7

/* Allocation caps for the SCM retry loops: a racing installer must
 * not grow a buffer without bound. */
#define BLOOD_MAX_CONFIG_BYTES (1024u * 1024u)
#define BLOOD_MAX_LIST_BYTES (16u * 1024u * 1024u)
#define BLOOD_MAX_LIST_ENTRIES 65536u

static int32_t map_error(DWORD err) {
    switch (err) {
    case ERROR_SERVICE_EXISTS:
    case ERROR_FILE_EXISTS:
        return ST_ALREADY_EXISTS;
    case ERROR_SERVICE_DOES_NOT_EXIST:
    case ERROR_FILE_NOT_FOUND:
    case ERROR_PATH_NOT_FOUND:
        return ST_NOT_FOUND;
    case ERROR_ACCESS_DENIED:
    case ERROR_PRIVILEGE_NOT_HELD:
        return ST_ACCESS_DENIED;
    case ERROR_SERVICE_ALREADY_RUNNING:
    case ERROR_SERVICE_NOT_ACTIVE:
    case ERROR_SERVICE_MARKED_FOR_DELETE:
        return ST_INVALID_STATE;
    case ERROR_INVALID_NAME:
    case ERROR_INVALID_PARAMETER:
    case ERROR_BAD_ARGUMENTS:
        return ST_INVALID_NAME;
    case ERROR_NOT_SUPPORTED:
        return ST_UNSUPPORTED;
    default:
        break;
    }
    /* err == 0 would otherwise report success on a failure path, and
     * err > INT32_MAX would negate to a positive value colliding with
     * the sentinels 1..7 (and negating 0x80000000 as int32_t is UB).
     * Saturate to -INT32_MAX. */
    if (err == 0 || err > (DWORD)INT32_MAX) {
        return -INT32_MAX;
    }
    return -(int32_t)err;
}

/* UTF-8 -> heap UTF-16 (NUL-terminated). Returns NULL on invalid
 * input. A NULL pointer with a non-zero length, or a length above
 * INT_MAX (which would wrap the `(int)len` argument negative and make
 * MultiByteToWideChar read past the slice), is rejected up front. */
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

/* Whether the slice holds an ASCII control character, a path
 * separator (`/` or `\`), or (when `forbid_sep` is 0) neither.
 * NULL with a non-zero length counts as bad. */
static int has_bad_byte(const uint8_t *bytes, size_t len, int forbid_sep) {
    size_t i;
    if (bytes == NULL) {
        return len > 0 ? 1 : 0;
    }
    for (i = 0; i < len; i++) {
        if (bytes[i] < 0x20 || bytes[i] == 0x7f) {
            return 1;
        }
        if (forbid_sep && (bytes[i] == '/' || bytes[i] == '\\')) {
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
    int32_t error;     /* sticky conversion failure (ST_INVALID_NAME / OOM) */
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
 * (the on-wire length fields are u32, so a larger `size_t` must never
 * silently truncate into a small u32). */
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
 * Conversion failure (including unpaired surrogates, via
 * WC_ERR_INVALID_CHARS) or OOM sets a sticky writer error instead of
 * silently writing "": a blank field would corrupt the name Blood
 * hands back. When the buffer already overflowed, only the length
 * is needed for the retry size, so no copy is allocated. */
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
        w->error = ST_INVALID_NAME;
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
        free(tmp);
        w->error = ST_INVALID_NAME;
        wr_field_bytes(w, "", 0);
        return;
    }
    wr_field_bytes(w, tmp, (size_t)needed - 1);
    free(tmp);
}

static int32_t finish_pack(writer_t *w) {
    if (w->size_overflow) {
        /* The required size cannot be represented in the u32 header;
         * saturate (Blood maps -INT32_MAX to the protocol code). */
        return -INT32_MAX;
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

/* --- SCM helpers ------------------------------------------------------- */

static SC_HANDLE open_manager(DWORD access) {
    return OpenSCManagerW(NULL, NULL, access);
}

/* Opens a service on a fresh manager handle. On success the caller owns
 * both handles; on failure *status holds the mapped status code. */
static SC_HANDLE open_service(const uint8_t *name, size_t name_len,
                              DWORD access, SC_HANDLE *manager_out,
                              int32_t *status) {
    wchar_t *wide_name;
    SC_HANDLE manager;
    SC_HANDLE service;
    *manager_out = NULL;
    if (name == NULL || name_len == 0 || has_nul(name, name_len)) {
        *status = ST_INVALID_NAME;
        return NULL;
    }
    wide_name = utf8_to_wide(name, name_len);
    if (wide_name == NULL) {
        *status = ST_INVALID_NAME;
        return NULL;
    }
    manager = open_manager(SC_MANAGER_CONNECT);
    if (manager == NULL) {
        *status = map_error(GetLastError());
        free(wide_name);
        return NULL;
    }
    service = OpenServiceW(manager, wide_name, access);
    if (service == NULL) {
        *status = map_error(GetLastError());
        CloseServiceHandle(manager);
        free(wide_name);
        return NULL;
    }
    free(wide_name);
    *manager_out = manager;
    *status = ST_OK;
    return service;
}

/* --- entry points ------------------------------------------------------ */

int32_t blood_win_svc_available(void) {
    SC_HANDLE manager = open_manager(SC_MANAGER_CONNECT);
    if (manager == NULL) {
        return 0;
    }
    CloseServiceHandle(manager);
    return 1;
}

int32_t blood_win_svc_install(const uint8_t *name, size_t name_len,
                              const uint8_t *display_name,
                              size_t display_len,
                              const uint8_t *binary_path, size_t binary_len,
                              const uint8_t *description,
                              size_t description_len, int32_t start_type,
                              const uint8_t *account, size_t account_len) {
    wchar_t *wide_name = NULL;
    wchar_t *wide_display = NULL;
    wchar_t *wide_binary = NULL;
    wchar_t *wide_description = NULL;
    wchar_t *wide_account = NULL;
    SC_HANDLE manager = NULL;
    SC_HANDLE service = NULL;
    int32_t status = ST_OK;

    /* Defense in depth mirroring the Blood-side validation (the Sys
     * ops are priv today, but the C entry points must stay safe if
     * ever exposed): non-empty/NUL-free name and binary path, no
     * separators or ASCII controls in the name, no ASCII controls in
     * the binary path, NUL-free optional fields (has_nul covers a
     * NULL pointer with a non-zero length), and a start type in
     * 0..=4. The Blood layer additionally enforces absolute/quoted
     * binary-path shape (CWE-428) before calling here. */
    if (name == NULL || name_len == 0 || has_nul(name, name_len) ||
        has_bad_byte(name, name_len, 1) ||
        binary_path == NULL || binary_len == 0 ||
        has_nul(binary_path, binary_len) ||
        has_bad_byte(binary_path, binary_len, 0) ||
        has_nul(display_name, display_len) ||
        has_nul(description, description_len) ||
        has_nul(account, account_len) ||
        start_type < 0 || start_type > 4) {
        return ST_INVALID_NAME;
    }
    wide_name = utf8_to_wide(name, name_len);
    wide_binary = utf8_to_wide(binary_path, binary_len);
    if (display_len > 0) {
        wide_display = utf8_to_wide(display_name, display_len);
    }
    if (description_len > 0) {
        wide_description = utf8_to_wide(description, description_len);
    }
    if (account_len > 0) {
        wide_account = utf8_to_wide(account, account_len);
    }
    if (wide_name == NULL || wide_binary == NULL ||
        (display_len > 0 && wide_display == NULL) ||
        (description_len > 0 && wide_description == NULL) ||
        (account_len > 0 && wide_account == NULL)) {
        status = ST_INVALID_NAME;
        goto done;
    }

    manager = open_manager(SC_MANAGER_CONNECT | SC_MANAGER_CREATE_SERVICE);
    if (manager == NULL) {
        status = map_error(GetLastError());
        goto done;
    }
    /* An empty display name defaults to the service name (the SCM
     * itself rejects an empty lpDisplayName). An empty account stays
     * NULL, i.e. the LocalSystem account. The returned handle needs
     * SERVICE_CHANGE_CONFIG (for the description below) and DELETE
     * so the rollback DeleteService below actually succeeds instead
     * of failing with ERROR_ACCESS_DENIED. */
    service = CreateServiceW(manager, wide_name,
                             display_len > 0 ? wide_display : wide_name,
                             SERVICE_CHANGE_CONFIG | DELETE,
                             SERVICE_WIN32_OWN_PROCESS,
                             (DWORD)start_type, SERVICE_ERROR_NORMAL,
                             wide_binary, NULL, NULL, NULL, wide_account,
                             NULL);
    if (service == NULL) {
        status = map_error(GetLastError());
        goto done;
    }
    if (wide_description != NULL) {
        SERVICE_DESCRIPTIONW desc;
        memset(&desc, 0, sizeof(desc));
        desc.lpDescription = wide_description;
        if (!ChangeServiceConfig2W(service, SERVICE_CONFIG_DESCRIPTION,
                                   &desc)) {
            /* Roll back the partial install: without this the service
             * stays registered (description-less) and every retry
             * fails with AlreadyExists. Capture the error first;
             * DeleteService overwrites it. Best-effort: the original
             * status is reported either way. */
            DWORD err = GetLastError();
            (void)DeleteService(service);
            status = map_error(err);
            goto done;
        }
    }
    status = ST_OK;

done:
    if (service != NULL) {
        CloseServiceHandle(service);
    }
    if (manager != NULL) {
        CloseServiceHandle(manager);
    }
    free(wide_name);
    free(wide_display);
    free(wide_binary);
    free(wide_description);
    free(wide_account);
    return status;
}

int32_t blood_win_svc_remove(const uint8_t *name, size_t name_len) {
    SC_HANDLE manager = NULL;
    SC_HANDLE service = NULL;
    int32_t status = ST_OK;

    service = open_service(name, name_len, DELETE, &manager, &status);
    if (service == NULL) {
        return status;
    }
    if (!DeleteService(service)) {
        status = map_error(GetLastError());
    }
    CloseServiceHandle(service);
    CloseServiceHandle(manager);
    return status;
}

int32_t blood_win_svc_start(const uint8_t *name, size_t name_len) {
    SC_HANDLE manager = NULL;
    SC_HANDLE service = NULL;
    int32_t status = ST_OK;

    service = open_service(name, name_len, SERVICE_START, &manager,
                           &status);
    if (service == NULL) {
        return status;
    }
    if (!StartServiceW(service, 0, NULL)) {
        status = map_error(GetLastError());
    }
    CloseServiceHandle(service);
    CloseServiceHandle(manager);
    return status;
}

int32_t blood_win_svc_stop(const uint8_t *name, size_t name_len) {
    SC_HANDLE manager = NULL;
    SC_HANDLE service = NULL;
    SERVICE_STATUS status_rec;
    int32_t status = ST_OK;

    service = open_service(name, name_len, SERVICE_STOP, &manager,
                           &status);
    if (service == NULL) {
        return status;
    }
    memset(&status_rec, 0, sizeof(status_rec));
    if (!ControlService(service, SERVICE_CONTROL_STOP, &status_rec)) {
        status = map_error(GetLastError());
    }
    CloseServiceHandle(service);
    CloseServiceHandle(manager);
    return status;
}

/* Fetches a service config into a heap buffer with a bounded retry
 * loop on ERROR_INSUFFICIENT_BUFFER (the config can grow between the
 * probe and the fetch). The allocation is at least
 * sizeof(QUERY_SERVICE_CONFIGW) and at most BLOOD_MAX_CONFIG_BYTES;
 * a successful result reports at least that struct size in `used`.
 * Returns NULL on any failure (including a denied best-effort open);
 * the caller owns the buffer. */
static LPQUERY_SERVICE_CONFIGW fetch_service_config(SC_HANDLE service,
                                                    DWORD *used_out) {
    LPQUERY_SERVICE_CONFIGW config = NULL;
    DWORD alloc = 0;
    int attempt;
    for (attempt = 0; attempt < 8; attempt++) {
        DWORD needed = 0;
        if (QueryServiceConfigW(service, config, alloc, &needed)) {
            if (needed < (DWORD)sizeof(QUERY_SERVICE_CONFIGW) ||
                alloc < (DWORD)sizeof(QUERY_SERVICE_CONFIGW)) {
                free(config);
                return NULL;
            }
            *used_out = needed;
            return config;
        }
        {
            DWORD err = GetLastError();
            DWORD want;
            LPQUERY_SERVICE_CONFIGW grown;
            if (err != ERROR_INSUFFICIENT_BUFFER || needed == 0 ||
                needed > (DWORD)BLOOD_MAX_CONFIG_BYTES) {
                free(config);
                return NULL;
            }
            want = needed;
            if (want < (DWORD)sizeof(QUERY_SERVICE_CONFIGW)) {
                want = (DWORD)sizeof(QUERY_SERVICE_CONFIGW);
            }
            if (want <= alloc) {
                free(config);
                return NULL;
            }
            grown = (LPQUERY_SERVICE_CONFIGW)malloc((size_t)want);
            if (grown == NULL) {
                free(config);
                return NULL;
            }
            free(config);
            config = grown;
            alloc = want;
        }
    }
    free(config);
    return NULL;
}

int32_t blood_win_svc_query(const uint8_t *name, size_t name_len,
                            uint8_t *out, size_t out_cap) {
    SC_HANDLE manager = NULL;
    SC_HANDLE service = NULL;
    SC_HANDLE config_service = NULL;
    wchar_t *wide_name = NULL;
    LPQUERY_SERVICE_CONFIGW config = NULL;
    SERVICE_STATUS_PROCESS status_rec;
    DWORD needed = 0;
    DWORD config_used = 0;
    const wchar_t *display_name = NULL;
    writer_t w;
    int32_t status = ST_OK;

    if (out == NULL && out_cap > 0) {
        return -(int32_t)ERROR_INVALID_PARAMETER;
    }
    /* Status is the required right; the display name is best-effort
     * via a separate SERVICE_QUERY_CONFIG open, so a caller holding
     * only status permission still gets its query. */
    service = open_service(name, name_len, SERVICE_QUERY_STATUS, &manager,
                           &status);
    if (service == NULL) {
        return status;
    }
    wide_name = utf8_to_wide(name, name_len);
    if (wide_name != NULL) {
        config_service = OpenServiceW(manager, wide_name,
                                      SERVICE_QUERY_CONFIG);
        free(wide_name);
        wide_name = NULL;
    }
    if (config_service != NULL) {
        config = fetch_service_config(config_service, &config_used);
        if (config != NULL && config_used >= (DWORD)sizeof(QUERY_SERVICE_CONFIGW)) {
            display_name = config->lpDisplayName;
        }
    }

    memset(&status_rec, 0, sizeof(status_rec));
    if (!QueryServiceStatusEx(service, SC_STATUS_PROCESS_INFO,
                              (LPBYTE)&status_rec, sizeof(status_rec),
                              &needed)) {
        DWORD err = GetLastError();
        status = map_error(err);
        goto done;
    }

    writer_init(&w, out, out_cap);
    wr_u32(&w, 0); /* total_len placeholder */
    wr_u32(&w, (uint32_t)status_rec.dwCurrentState);
    wr_u32(&w, (uint32_t)status_rec.dwProcessId);
    /* Name: the caller supplied it; echo it back for a uniform shape. */
    wr_field_bytes(&w, name, name_len);
    wr_field_wide(&w, display_name);
    status = finish_pack(&w);

done:
    free(config);
    if (config_service != NULL) {
        CloseServiceHandle(config_service);
    }
    CloseServiceHandle(service);
    CloseServiceHandle(manager);
    return status;
}

int32_t blood_win_svc_list(uint8_t *out, size_t out_cap) {
    SC_HANDLE manager = NULL;
    LPENUM_SERVICE_STATUS_PROCESSW entries = NULL;
    DWORD alloc_len = 0;
    DWORD needed = 0;
    DWORD count = 0;
    DWORD i;
    writer_t w;
    int32_t status = ST_OK;
    int fetched = 0;
    int attempt;

    if (out == NULL && out_cap > 0) {
        return -(int32_t)ERROR_INVALID_PARAMETER;
    }
    manager = open_manager(SC_MANAGER_CONNECT | SC_MANAGER_ENUMERATE_SERVICE);
    if (manager == NULL) {
        return map_error(GetLastError());
    }
    /* Bounded retry from scratch: a service installed (or renamed)
     * between calls makes EnumServicesStatusExW answer
     * ERROR_MORE_DATA. Each retry must strictly grow the buffer
     * (capped at BLOOD_MAX_LIST_BYTES), so a racing installer cannot
     * loop forever; 256 attempts is far beyond any real growth. */
    for (attempt = 0; attempt < 256 && !fetched; attempt++) {
        DWORD err;
        needed = 0;
        count = 0;
        if (EnumServicesStatusExW(manager, SC_ENUM_PROCESS_INFO,
                                  SERVICE_WIN32, SERVICE_STATE_ALL,
                                  (LPBYTE)entries, alloc_len, &needed,
                                  &count, NULL, NULL)) {
            fetched = 1;
            break;
        }
        err = GetLastError();
        if (err != ERROR_MORE_DATA) {
            status = map_error(err);
            goto done;
        }
        if (needed == 0 || needed > (DWORD)BLOOD_MAX_LIST_BYTES ||
            needed <= alloc_len) {
            status = -INT32_MAX;
            goto done;
        }
        {
            LPENUM_SERVICE_STATUS_PROCESSW grown =
                (LPENUM_SERVICE_STATUS_PROCESSW)malloc((size_t)needed);
            if (grown == NULL) {
                status = -(int32_t)ERROR_NOT_ENOUGH_MEMORY;
                goto done;
            }
            free(entries);
            entries = grown;
            alloc_len = needed;
        }
    }
    if (!fetched) {
        status = -INT32_MAX;
        goto done;
    }
    /* Never index past the buffer the call actually filled. */
    if (count > BLOOD_MAX_LIST_ENTRIES ||
        (DWORD)((size_t)count * sizeof(ENUM_SERVICE_STATUS_PROCESSW)) > alloc_len ||
        (count > 0 && entries == NULL)) {
        status = -INT32_MAX;
        goto done;
    }

    writer_init(&w, out, out_cap);
    wr_u32(&w, 0); /* total_len placeholder */
    wr_u32(&w, (uint32_t)count);
    for (i = 0; i < count; i++) {
        wr_u32(&w, (uint32_t)entries[i].ServiceStatusProcess.dwCurrentState);
        wr_u32(&w, (uint32_t)entries[i].ServiceStatusProcess.dwProcessId);
        wr_field_wide(&w, entries[i].lpServiceName);
        wr_field_wide(&w, entries[i].lpDisplayName);
    }
    status = finish_pack(&w);

done:
    free(entries);
    CloseServiceHandle(manager);
    return status;
}
