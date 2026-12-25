/* Unix implementation of the OS process-environment interface
 * (Linux/macOS).
 *
 * These entry points call the real libc environment APIs
 * (setenv/unsetenv/getenv). On POSIX those mutate the global
 * char **environ, which cannot be made safe against concurrent
 * getenv() calls in external C code, so every operation here is
 * serialized by a process-wide pthread mutex. For `get`, the value
 * bytes are copied into the caller's buffer while the lock is held,
 * so no pointer into `environ` ever escapes the lock.
 *
 * Status codes (shared with c/env_os_win.c):
 *   0 ST_OK, 1 ST_NOT_FOUND, 2 ST_INVALID, 3 ST_BUFFER_TOO_SMALL,
 *   4 ST_OOM, 5 ST_OS_ERROR, 6 ST_INVALID_UTF8 (defined here for the
 *   shared numbering; only the Windows shim returns it, for an
 *   unpaired UTF-16 surrogate in the OS value).
 */
#define _POSIX_C_SOURCE 200809L

#include <errno.h>
#include <pthread.h>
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

static pthread_mutex_t g_env_lock = PTHREAD_MUTEX_INITIALIZER;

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

/* Copy `len` bytes into a fresh NUL-terminated heap buffer. The
 * caller owns the result and must pass it to wipe_free() with the
 * same `len`. Returns NULL on allocation failure (including the
 * len == SIZE_MAX overflow case). */
static char *copy_bytes_terminated(const uint8_t *bytes, size_t len) {
    char *copy;
    if (len == SIZE_MAX) {
        return NULL;
    }
    copy = (char *)malloc(len + 1u);
    if (copy == NULL) {
        return NULL;
    }
    if (len > 0) {
        memcpy(copy, bytes, len);
    }
    copy[len] = '\0';
    return copy;
}

/* Zero and free a buffer produced by copy_bytes_terminated().
 * The wipe goes through a volatile pointer so the optimizer
 * cannot dead-store-eliminate it as a write to freed memory. */
static void wipe_free(char *p, size_t len) {
    if (p != NULL) {
        volatile unsigned char *vp = (volatile unsigned char *)p;
        size_t i;
        for (i = 0; i < len + 1u; i++) {
            vp[i] = 0;
        }
        free(p);
    }
}

int32_t blood_env_os_set(const uint8_t *key, size_t key_len,
                         const uint8_t *val, size_t val_len) {
    int32_t st;
    char *k;
    char *v;
    int rc;
    int saved_errno;

    st = validate_key(key, key_len);
    if (st != ST_OK) {
        return st;
    }
    st = validate_value(val, val_len);
    if (st != ST_OK) {
        return st;
    }
    if (key_len == SIZE_MAX || val_len == SIZE_MAX) {
        return ST_INVALID;
    }
    k = copy_bytes_terminated(key, key_len);
    if (k == NULL) {
        return ST_OOM;
    }
    v = copy_bytes_terminated(val, val_len);
    if (v == NULL) {
        wipe_free(k, key_len);
        return ST_OOM;
    }
    pthread_mutex_lock(&g_env_lock);
    rc = setenv(k, v, 1);
    saved_errno = errno;
    pthread_mutex_unlock(&g_env_lock);
    wipe_free(v, val_len);
    wipe_free(k, key_len);
    if (rc != 0) {
        return saved_errno == ENOMEM ? ST_OOM : ST_OS_ERROR;
    }
    return ST_OK;
}

int32_t blood_env_os_unset(const uint8_t *key, size_t key_len) {
    int32_t st;
    char *k;
    int rc;
    int saved_errno;

    st = validate_key(key, key_len);
    if (st != ST_OK) {
        return st;
    }
    if (key_len == SIZE_MAX) {
        return ST_INVALID;
    }
    k = copy_bytes_terminated(key, key_len);
    if (k == NULL) {
        return ST_OOM;
    }
    pthread_mutex_lock(&g_env_lock);
    rc = unsetenv(k);
    saved_errno = errno;
    pthread_mutex_unlock(&g_env_lock);
    wipe_free(k, key_len);
    if (rc != 0) {
        return saved_errno == ENOMEM ? ST_OOM : ST_OS_ERROR;
    }
    return ST_OK;
}

int32_t blood_env_os_get(const uint8_t *key, size_t key_len,
                         uint8_t *out_buf, size_t out_cap,
                         size_t *out_len) {
    int32_t st;
    char *k;
    const char *value;
    size_t len;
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
    if (key_len == SIZE_MAX) {
        return ST_INVALID;
    }
    k = copy_bytes_terminated(key, key_len);
    if (k == NULL) {
        return ST_OOM;
    }
    pthread_mutex_lock(&g_env_lock);
    value = getenv(k);
    if (value == NULL) {
        result = ST_NOT_FOUND;
    } else {
        /* Copy the bytes while holding the lock: `value` points into
         * `environ`, which a concurrent setenv/unsetenv (including
         * from external C code that ignores this lock) may free or
         * rewrite as soon as the lock is released. */
        len = strlen(value);
        *out_len = len;
        if (len > out_cap) {
            result = ST_BUFFER_TOO_SMALL;
        } else {
            if (len > 0) {
                memcpy(out_buf, value, len);
            }
            result = ST_OK;
        }
    }
    pthread_mutex_unlock(&g_env_lock);
    wipe_free(k, key_len);
    return result;
}
