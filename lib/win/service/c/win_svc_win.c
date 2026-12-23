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
 * negative = -(Win32 error code) for ServiceError.SystemError.
 *
 * Service names, binary paths, and account names are never copied into a
 * diagnostic; error paths return only the numeric status.
 */
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0600
#endif
#include <windows.h>
#include <winsvc.h>

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define ST_OK 0
#define ST_UNSUPPORTED 1
#define ST_NOT_FOUND 2
#define ST_ALREADY_EXISTS 3
#define ST_ACCESS_DENIED 4
#define ST_INVALID_STATE 5
#define ST_INVALID_NAME 6
#define ST_BUFFER_TOO_SMALL 7

/* Access masks: connect/create/enumerate on the manager, and the verbs
 * each operation needs on the service itself. SERVICE_ALL_ACCESS on the
 * service handle keeps CreateServiceW+description and start/stop simple;
 * it still requires an administrator, which creating a service implies. */
#define BLOOD_SCM_ACCESS \
    (SC_MANAGER_CONNECT | SC_MANAGER_CREATE_SERVICE | SC_MANAGER_ENUMERATE_SERVICE)

static int32_t map_error(DWORD err) {
    switch (err) {
    case ERROR_SERVICE_EXISTS:
        return ST_ALREADY_EXISTS;
    case ERROR_SERVICE_DOES_NOT_EXIST:
    case ERROR_FILE_NOT_FOUND:
        return ST_NOT_FOUND;
    case ERROR_ACCESS_DENIED:
    case ERROR_PRIVILEGE_NOT_HELD:
        return ST_ACCESS_DENIED;
    case ERROR_SERVICE_ALREADY_RUNNING:
    case ERROR_SERVICE_NOT_ACTIVE:
    case ERROR_SERVICE_MARKED_FOR_DELETE:
        return ST_INVALID_STATE;
    case ERROR_INVALID_NAME:
    case ERROR_BAD_ARGUMENTS:
        return ST_INVALID_NAME;
    case ERROR_NOT_SUPPORTED:
        return ST_UNSUPPORTED;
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

    if (name == NULL || name_len == 0 || has_nul(name, name_len) ||
        binary_path == NULL || binary_len == 0 ||
        has_nul(binary_path, binary_len) ||
        has_nul(display_name, display_len) ||
        has_nul(description, description_len) ||
        has_nul(account, account_len)) {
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

    manager = open_manager(BLOOD_SCM_ACCESS);
    if (manager == NULL) {
        status = map_error(GetLastError());
        goto done;
    }
    /* An empty display name defaults to the service name (the SCM
     * itself rejects an empty lpDisplayName). An empty account stays
     * NULL, i.e. the LocalSystem account. */
    service = CreateServiceW(manager, wide_name,
                             display_len > 0 ? wide_display : wide_name,
                             SERVICE_ALL_ACCESS, SERVICE_WIN32_OWN_PROCESS,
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
            /* The service exists but its description could not be set;
             * report the failure rather than half-succeeding silently. */
            status = map_error(GetLastError());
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

    service = open_service(name, name_len,
                           DELETE | SERVICE_QUERY_STATUS, &manager,
                           &status);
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

    service = open_service(name, name_len,
                           SERVICE_START | SERVICE_QUERY_STATUS, &manager,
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

    service = open_service(name, name_len,
                           SERVICE_STOP | SERVICE_QUERY_STATUS, &manager,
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

int32_t blood_win_svc_query(const uint8_t *name, size_t name_len,
                            uint8_t *out, size_t out_cap) {
    SC_HANDLE manager = NULL;
    SC_HANDLE service = NULL;
    LPQUERY_SERVICE_CONFIGW config = NULL;
    SERVICE_STATUS_PROCESS status_rec;
    DWORD needed = 0;
    DWORD display_len = 0;
    writer_t w;
    int32_t status = ST_OK;

    service = open_service(name, name_len, SERVICE_QUERY_CONFIG |
                           SERVICE_QUERY_STATUS, &manager, &status);
    if (service == NULL) {
        return status;
    }

    /* Display name via a sized QueryServiceConfigW probe. */
    if (!QueryServiceConfigW(service, NULL, 0, &needed) &&
        GetLastError() != ERROR_INSUFFICIENT_BUFFER) {
        status = map_error(GetLastError());
        goto done;
    }
    config = (LPQUERY_SERVICE_CONFIGW)malloc(needed > 0 ? needed : 1);
    if (config == NULL) {
        status = -(int32_t)ERROR_NOT_ENOUGH_MEMORY;
        goto done;
    }
    if (!QueryServiceConfigW(service, config, needed, &needed)) {
        status = map_error(GetLastError());
        goto done;
    }
    display_len = 0;
    if (config->lpDisplayName != NULL) {
        while (config->lpDisplayName[display_len] != L'\0') {
            display_len++;
        }
    }

    memset(&status_rec, 0, sizeof(status_rec));
    if (!QueryServiceStatusEx(service, SC_STATUS_PROCESS_INFO,
                              (LPBYTE)&status_rec, sizeof(status_rec),
                              &needed)) {
        status = map_error(GetLastError());
        goto done;
    }

    w.buf = out;
    w.cap = out_cap;
    w.pos = 0;
    w.overflow = 0;
    wr_u32(&w, 0); /* total_len placeholder */
    wr_u32(&w, (uint32_t)status_rec.dwCurrentState);
    wr_u32(&w, (uint32_t)status_rec.dwProcessId);
    /* Name: the caller supplied it; echo it back for a uniform shape. */
    wr_field_bytes(&w, name, name_len);
    wr_field_wide(&w, config->lpDisplayName);
    (void)display_len;
    status = finish_pack(&w);

done:
    free(config);
    CloseServiceHandle(service);
    CloseServiceHandle(manager);
    return status;
}

int32_t blood_win_svc_list(uint8_t *out, size_t out_cap) {
    SC_HANDLE manager = NULL;
    LPENUM_SERVICE_STATUS_PROCESSW entries = NULL;
    DWORD needed = 0;
    DWORD count = 0;
    DWORD i;
    writer_t w;
    int32_t status = ST_OK;

    manager = open_manager(BLOOD_SCM_ACCESS);
    if (manager == NULL) {
        return map_error(GetLastError());
    }
    if (!EnumServicesStatusExW(manager, SC_ENUM_PROCESS_INFO,
                               SERVICE_WIN32, SERVICE_STATE_ALL, NULL, 0,
                               &needed, &count, NULL, NULL) &&
        GetLastError() != ERROR_MORE_DATA) {
        status = map_error(GetLastError());
        goto done;
    }
    if (needed > 0) {
        entries = (LPENUM_SERVICE_STATUS_PROCESSW)malloc(needed);
        if (entries == NULL) {
            status = -(int32_t)ERROR_NOT_ENOUGH_MEMORY;
            goto done;
        }
        if (!EnumServicesStatusExW(manager, SC_ENUM_PROCESS_INFO,
                                   SERVICE_WIN32, SERVICE_STATE_ALL,
                                   (LPBYTE)entries, needed, &needed,
                                   &count, NULL, NULL)) {
            status = map_error(GetLastError());
            goto done;
        }
    }

    w.buf = out;
    w.cap = out_cap;
    w.pos = 0;
    w.overflow = 0;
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
