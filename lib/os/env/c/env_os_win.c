/* Windows implementation of the OS process-environment interface.
 *
 * These entry points call the real Win32 environment APIs
 * (SetEnvironmentVariableW/GetEnvironmentVariableW). Every
 * operation is serialized by a process-wide SRWLOCK (exclusive for
 * set/unset, shared for get); the operating system additionally
 * locks the process environment block internally for its own
 * calls.
 *
 * Status codes (shared with c/env_os_unix.c):
 *   0 ST_OK, 1 ST_NOT_FOUND, 2 ST_INVALID, 3 ST_BUFFER_TOO_SMALL,
 *   4 ST_OOM, 5 ST_OS_ERROR, 6 ST_INVALID_UTF8 (Windows only in
 *   practice: an unpaired UTF-16 surrogate in the OS value).
 */
#define WIN32_LEAN_AND_MEAN 1

#include <windows.h>

#include <limits.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

enum {
    ST_OK = 0,
    ST_NOT_FOUND = 1,
    ST_INVALID = 2,
    ST_BUFFER_TOO_SMALL = 3,
    ST_OOM = 4,
    ST_OS_ERROR = 5,
    ST_INVALID_UTF8 = 6
};

static SRWLOCK g_env_lock = SRWLOCK_INIT;

int32_t blood_env_os_set(const uint8_t *key, size_t key_len,
                         const uint8_t *val, size_t val_len);
int32_t blood_env_os_unset(const uint8_t *key, size_t key_len);
int32_t blood_env_os_get(const uint8_t *key, size_t key_len,
                         uint8_t *out_buf, size_t out_cap,
                         size_t *out_len);

/* Validate a key: non-NULL, non-empty, no '=' and no NUL. */
static int32_t validate_key(const uint8_t *key, size_t key_len) {
    size_t i;
    if (key == NULL || key_len == 0) {
        return ST_INVALID;
    }
    for (i = 0; i < key_len; i++) {
        if (key[i] == (uint8_t)'=' || key[i] == (uint8_t)'\0') {
            return ST_INVALID;
        }
    }
    return ST_OK;
}

/* Validate a value: NULL is only allowed for an empty value, and no
 * NUL bytes are allowed anywhere. */
static int32_t validate_value(const uint8_t *val, size_t val_len) {
    size_t i;
    if (val_len > 0 && val == NULL) {
        return ST_INVALID;
    }
    for (i = 0; i < val_len; i++) {
        if (val[i] == (uint8_t)'\0') {
            return ST_INVALID;
        }
    }
    return ST_OK;
}

/* Zero and free a heap buffer of `count` elements of `elem_size`
 * bytes (a key/value copy). SecureZeroMemory is not subject to
 * dead-store elimination by the optimizer. */
static void wipe_free_bytes(void *p, size_t count, size_t elem_size) {
    if (p != NULL) {
        SecureZeroMemory(p, count * elem_size);
        free(p);
    }
}

/* Convert UTF-8 bytes to a NUL-terminated wide string. On success
 * `*out_wide` owns a heap buffer of (*width_chars + 1) wchar_t
 * elements (the caller releases it with wipe_free_bytes()) and
 * *width_chars is the character count excluding the terminator.
 * Invalid UTF-8 (or a byte count that cannot be passed to
 * MultiByteToWideChar's int parameter) is ST_INVALID. */
static int32_t utf8_to_wide(const uint8_t *bytes, size_t len,
                            wchar_t **out_wide, size_t *width_chars) {
    int needed;
    int got;
    wchar_t *wide;

    *out_wide = NULL;
    *width_chars = 0;
    if (len == 0) {
        wide = (wchar_t *)malloc(sizeof(wchar_t));
        if (wide == NULL) {
            return ST_OOM;
        }
        wide[0] = L'\0';
        *out_wide = wide;
        return ST_OK;
    }
    if (bytes == NULL || len > (size_t)INT_MAX) {
        return ST_INVALID;
    }
    needed = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
                                 (LPCCH)bytes, (int)len, NULL, 0);
    if (needed <= 0 || needed >= INT_MAX) {
        return ST_INVALID;
    }
    if ((size_t)needed + 1u > SIZE_MAX / sizeof(wchar_t)) {
        return ST_OOM;
    }
    wide = (wchar_t *)malloc(((size_t)needed + 1u) * sizeof(wchar_t));
    if (wide == NULL) {
        return ST_OOM;
    }
    got = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
                              (LPCCH)bytes, (int)len, wide, needed + 1);
    if (got != needed) {
        wipe_free_bytes(wide, (size_t)needed + 1u, sizeof(wchar_t));
        return ST_INVALID;
    }
    /* The first probe counted characters excluding any terminator,
     * and the input contains no NUL; pin the terminator ourselves
     * regardless of whether the conversion appended one. */
    wide[needed] = L'\0';
    *out_wide = wide;
    *width_chars = (size_t)needed;
    return ST_OK;
}

int32_t blood_env_os_set(const uint8_t *key, size_t key_len,
                         const uint8_t *val, size_t val_len) {
    int32_t st;
    wchar_t *wkey = NULL;
    wchar_t *wval = NULL;
    size_t key_chars = 0;
    size_t val_chars = 0;
    BOOL ok;
    DWORD err;
    int32_t result;

    st = validate_key(key, key_len);
    if (st != ST_OK) {
        return st;
    }
    st = validate_value(val, val_len);
    if (st != ST_OK) {
        return st;
    }
    st = utf8_to_wide(key, key_len, &wkey, &key_chars);
    if (st != ST_OK) {
        return st;
    }
    st = utf8_to_wide(val, val_len, &wval, &val_chars);
    if (st != ST_OK) {
        wipe_free_bytes(wkey, key_chars + 1u, sizeof(wchar_t));
        return st;
    }
    AcquireSRWLockExclusive(&g_env_lock);
    ok = SetEnvironmentVariableW(wkey, wval);
    err = ok ? ERROR_SUCCESS : GetLastError();
    ReleaseSRWLockExclusive(&g_env_lock);
    wipe_free_bytes(wval, val_chars + 1u, sizeof(wchar_t));
    wipe_free_bytes(wkey, key_chars + 1u, sizeof(wchar_t));
    if (ok) {
        result = ST_OK;
    } else if (err == ERROR_NOT_ENOUGH_MEMORY || err == ERROR_OUTOFMEMORY) {
        result = ST_OOM;
    } else {
        result = ST_OS_ERROR;
    }
    return result;
}

int32_t blood_env_os_unset(const uint8_t *key, size_t key_len) {
    int32_t st;
    wchar_t *wkey = NULL;
    size_t key_chars = 0;
    BOOL ok;
    DWORD err;
    int32_t result;

    st = validate_key(key, key_len);
    if (st != ST_OK) {
        return st;
    }
    st = utf8_to_wide(key, key_len, &wkey, &key_chars);
    if (st != ST_OK) {
        return st;
    }
    AcquireSRWLockExclusive(&g_env_lock);
    ok = SetEnvironmentVariableW(wkey, NULL);
    err = ok ? ERROR_SUCCESS : GetLastError();
    ReleaseSRWLockExclusive(&g_env_lock);
    wipe_free_bytes(wkey, key_chars + 1u, sizeof(wchar_t));
    if (ok || err == ERROR_ENVVAR_NOT_FOUND) {
        /* Deleting a variable that does not exist is a success,
         * matching POSIX unsetenv's idempotency. */
        result = ST_OK;
    } else if (err == ERROR_NOT_ENOUGH_MEMORY || err == ERROR_OUTOFMEMORY) {
        result = ST_OOM;
    } else {
        result = ST_OS_ERROR;
    }
    return result;
}

int32_t blood_env_os_get(const uint8_t *key, size_t key_len,
                         uint8_t *out_buf, size_t out_cap,
                         size_t *out_len) {
    int32_t st;
    wchar_t *wkey = NULL;
    wchar_t *wbuf = NULL;
    size_t key_chars = 0;
    DWORD n;
    DWORD got;
    DWORD err;
    int needed;
    size_t utf8_len;
    int32_t result;

    if (out_len == NULL) {
        return ST_INVALID;
    }
    *out_len = 0;
    if (out_cap > 0 && out_buf == NULL) {
        return ST_INVALID;
    }
    st = validate_key(key, key_len);
    if (st != ST_OK) {
        return st;
    }
    st = utf8_to_wide(key, key_len, &wkey, &key_chars);
    if (st != ST_OK) {
        return st;
    }

    AcquireSRWLockShared(&g_env_lock);
    SetLastError(0);
    n = GetEnvironmentVariableW(wkey, NULL, 0);
    if (n == 0) {
        err = GetLastError();
        ReleaseSRWLockShared(&g_env_lock);
        wipe_free_bytes(wkey, key_chars + 1u, sizeof(wchar_t));
        if (err == ERROR_ENVVAR_NOT_FOUND) {
            return ST_NOT_FOUND;
        }
        if (err == ERROR_SUCCESS) {
            /* Present but empty: the probe returns 0 for an
             * empty-string variable, distinguished from a missing
             * one only by the last-error code above. */
            *out_len = 0;
            return ST_OK;
        }
        return ST_OS_ERROR;
    }
    if ((size_t)n > SIZE_MAX / sizeof(wchar_t)) {
        ReleaseSRWLockShared(&g_env_lock);
        wipe_free_bytes(wkey, key_chars + 1u, sizeof(wchar_t));
        return ST_OOM;
    }
    wbuf = (wchar_t *)malloc((size_t)n * sizeof(wchar_t));
    if (wbuf == NULL) {
        ReleaseSRWLockShared(&g_env_lock);
        wipe_free_bytes(wkey, key_chars + 1u, sizeof(wchar_t));
        return ST_OOM;
    }
    SetLastError(0);
    got = GetEnvironmentVariableW(wkey, wbuf, n);
    err = GetLastError();
    if (got == 0) {
        ReleaseSRWLockShared(&g_env_lock);
        wipe_free_bytes(wbuf, (size_t)n, sizeof(wchar_t));
        wipe_free_bytes(wkey, key_chars + 1u, sizeof(wchar_t));
        if (err == ERROR_ENVVAR_NOT_FOUND) {
            return ST_NOT_FOUND;
        }
        if (err == ERROR_SUCCESS) {
            /* An empty-string variable copies zero characters. */
            *out_len = 0;
            return ST_OK;
        }
        return ST_OS_ERROR;
    }
    if (got >= n) {
        /* The value grew between the probe and the copy (only
         * possible from code that does not take this lock). Report
         * an upper bound on the UTF-8 size so the caller retries
         * with a larger buffer. */
        ReleaseSRWLockShared(&g_env_lock);
        wipe_free_bytes(wbuf, (size_t)n, sizeof(wchar_t));
        wipe_free_bytes(wkey, key_chars + 1u, sizeof(wchar_t));
        if ((size_t)got > SIZE_MAX / 3u) {
            return ST_OS_ERROR;
        }
        /* At most 3 UTF-8 bytes per UTF-16 code unit. */
        *out_len = (size_t)got * 3u;
        return ST_BUFFER_TOO_SMALL;
    }
    if (got > (DWORD)INT_MAX) {
        ReleaseSRWLockShared(&g_env_lock);
        wipe_free_bytes(wbuf, (size_t)n, sizeof(wchar_t));
        wipe_free_bytes(wkey, key_chars + 1u, sizeof(wchar_t));
        return ST_INVALID;
    }
    needed = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wbuf,
                                 (int)got, NULL, 0, NULL, NULL);
    if (needed <= 0) {
        ReleaseSRWLockShared(&g_env_lock);
        wipe_free_bytes(wbuf, (size_t)n, sizeof(wchar_t));
        wipe_free_bytes(wkey, key_chars + 1u, sizeof(wchar_t));
        /* WC_ERR_INVALID_CHARS rejects unpaired UTF-16 surrogates,
         * which are not valid UTF-8 values. */
        return ST_INVALID_UTF8;
    }
    utf8_len = (size_t)needed;
    *out_len = utf8_len;
    if (utf8_len > out_cap) {
        result = ST_BUFFER_TOO_SMALL;
    } else {
        int written = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS,
                                          wbuf, (int)got, (LPSTR)out_buf,
                                          (int)utf8_len, NULL, NULL);
        if (written < 0 || (size_t)written != utf8_len) {
            result = ST_OS_ERROR;
        } else {
            result = ST_OK;
        }
    }
    ReleaseSRWLockShared(&g_env_lock);
    wipe_free_bytes(wbuf, (size_t)n, sizeof(wchar_t));
    wipe_free_bytes(wkey, key_chars + 1u, sizeof(wchar_t));
    return result;
}
