/* keyring: Linux kernel key-retention service shim.
 *
 * On Linux this invokes the kernel syscalls directly via
 * <sys/syscall.h> (`SYS_add_key`, `SYS_request_key`, `SYS_keyctl`) —
 * no external `libkeyutils` dependency and no dynamic loading.
 * On every other platform (macOS, Windows) `__linux__` is undefined,
 * so the `#else` branch below is compiled instead and every entry
 * point returns `-ENOSYS` (`-38`); `blood_keyring_available` returns 0.
 * The signatures are identical on both branches, so the Blood side
 * (`src/native.blood`) links unchanged on every OS.
 *
 * ABI shared with src/native.blood:
 *   - `blood_keyring_available()` returns 1 when a `keyctl`
 *     `KEYCTL_GET_KEYRING_ID` probe succeeds (or answers `ENOKEY`,
 *     which still means keyrings work), 0 otherwise.
 *   - `blood_keyring_add_key(type, desc, payload, keyring)` and
 *     `blood_keyring_request_key(type, desc, callout, dest)` return a
 *     key serial (`key_serial_t`, > 0) on success, or `-errno`.
 *   - `blood_keyring_keyctl_*` return the syscall result (>= 0) on
 *     success, or `-errno`. For `keyctl_read` / `keyctl_describe` a
 *     zero-length buffer is the kernel size probe.
 *   - String arguments (type / description / callout) travel as
 *     `(bytes, len)` pairs; the shim copies them into NUL-terminated
 *     stack buffers and rejects embedded NULs / over-long values with
 *     `-EINVAL`. No key payload or description is ever copied into a
 *     diagnostic; failures return only the numeric errno.
 */
#if defined(__linux__) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE 1
#endif

#include <stddef.h>
#include <stdint.h>

#ifdef __linux__

#include <errno.h>
#include <string.h>
#include <sys/syscall.h>
#include <unistd.h>

#ifndef SYS_add_key
#error "SYS_add_key is not defined on this Linux target"
#endif
#ifndef SYS_request_key
#error "SYS_request_key is not defined on this Linux target"
#endif
#ifndef SYS_keyctl
#error "SYS_keyctl is not defined on this Linux target"
#endif

/* keyctl(2) operation numbers (include/uapi/linux/keyctl.h). Defined
 * locally so the shim needs no kernel-header package at build time. */
#define BLOOD_KEYCTL_GET_KEYRING_ID 0
#define BLOOD_KEYCTL_UPDATE 2
#define BLOOD_KEYCTL_REVOKE 3
#define BLOOD_KEYCTL_DESCRIBE 6
#define BLOOD_KEYCTL_UNLINK 9
#define BLOOD_KEYCTL_SEARCH 10
#define BLOOD_KEYCTL_READ 11
#define BLOOD_KEYCTL_SET_TIMEOUT 15
#define BLOOD_KEYCTL_INVALIDATE 21

/* KEY_SPEC_* values (include/uapi/linux/key.h). */
#define BLOOD_KEY_SPEC_PROCESS_KEYRING (-2)
#define BLOOD_KEY_SPEC_SESSION_KEYRING (-3)
#define BLOOD_KEY_SPEC_USER_KEYRING (-4)

#define BLOOD_KEYRING_MAX_TYPE_LEN 255u
#define BLOOD_KEYRING_MAX_DESC_LEN 4095u
#define BLOOD_KEYRING_MAX_CALLOUT_LEN 4095u

static long blood_keyring_do_keyctl(int cmd, long arg2, long arg3, long arg4,
                                    long arg5) {
    long rc = (long)syscall(SYS_keyctl, (long)cmd, arg2, arg3, arg4, arg5);
    if (rc < 0) {
        return -(long)errno;
    }
    return rc;
}

/* Copy a (bytes, len) field into a NUL-terminated buffer. Returns 0 on
 * success, -1 when the field contains a NUL or exceeds the buffer. */
static int blood_keyring_copy_cstr(char *dst, size_t dst_cap,
                                   const uint8_t *src, size_t len) {
    size_t i;
    if (len >= dst_cap) {
        return -1;
    }
    if (len > 0 && src == NULL) {
        return -1;
    }
    for (i = 0; i < len; i++) {
        if (src[i] == 0) {
            return -1;
        }
        dst[i] = (char)src[i];
    }
    dst[len] = '\0';
    return 0;
}

int32_t blood_keyring_available(void) {
    static const long specs[3] = {BLOOD_KEY_SPEC_PROCESS_KEYRING,
                                  BLOOD_KEY_SPEC_SESSION_KEYRING,
                                  BLOOD_KEY_SPEC_USER_KEYRING};
    size_t i;
    for (i = 0; i < sizeof(specs) / sizeof(specs[0]); i++) {
        long rc = blood_keyring_do_keyctl(BLOOD_KEYCTL_GET_KEYRING_ID,
                                          specs[i], 0, 0, 0);
        if (rc >= 0 || rc == -(long)ENOKEY) {
            return 1;
        }
    }
    return 0;
}

int32_t blood_keyring_add_key(const uint8_t *type, size_t type_len,
                              const uint8_t *desc, size_t desc_len,
                              const uint8_t *payload, size_t payload_len,
                              int32_t keyring) {
    char type_buf[BLOOD_KEYRING_MAX_TYPE_LEN + 1];
    char desc_buf[BLOOD_KEYRING_MAX_DESC_LEN + 1];
    const void *payload_ptr;
    long rc;
    if (type_len == 0 ||
        blood_keyring_copy_cstr(type_buf, sizeof(type_buf), type,
                                type_len) != 0 ||
        blood_keyring_copy_cstr(desc_buf, sizeof(desc_buf), desc,
                                desc_len) != 0) {
        return -(int32_t)EINVAL;
    }
    payload_ptr = payload_len > 0 ? (const void *)payload : NULL;
    rc = (long)syscall(SYS_add_key, type_buf, desc_buf, payload_ptr,
                       (unsigned long)payload_len, (long)keyring);
    if (rc < 0) {
        return -(int32_t)errno;
    }
    return (int32_t)rc;
}

int32_t blood_keyring_request_key(const uint8_t *type, size_t type_len,
                                  const uint8_t *desc, size_t desc_len,
                                  const uint8_t *callout, size_t callout_len,
                                  int32_t dest_keyring) {
    char type_buf[BLOOD_KEYRING_MAX_TYPE_LEN + 1];
    char desc_buf[BLOOD_KEYRING_MAX_DESC_LEN + 1];
    char callout_buf[BLOOD_KEYRING_MAX_CALLOUT_LEN + 1];
    const char *callout_ptr = NULL;
    long rc;
    if (type_len == 0 ||
        blood_keyring_copy_cstr(type_buf, sizeof(type_buf), type,
                                type_len) != 0 ||
        blood_keyring_copy_cstr(desc_buf, sizeof(desc_buf), desc,
                                desc_len) != 0) {
        return -(int32_t)EINVAL;
    }
    if (callout_len > 0) {
        if (blood_keyring_copy_cstr(callout_buf, sizeof(callout_buf),
                                    callout, callout_len) != 0) {
            return -(int32_t)EINVAL;
        }
        callout_ptr = callout_buf;
    }
    rc = (long)syscall(SYS_request_key, type_buf, desc_buf, callout_ptr,
                       (long)dest_keyring);
    if (rc < 0) {
        return -(int32_t)errno;
    }
    return (int32_t)rc;
}

int64_t blood_keyring_keyctl_read(int32_t key_id, uint8_t *buf,
                                  size_t buf_len) {
    return (int64_t)blood_keyring_do_keyctl(
        BLOOD_KEYCTL_READ, (long)key_id,
        buf_len > 0 ? (long)(uintptr_t)buf : 0L, (long)buf_len, 0L);
}

int64_t blood_keyring_keyctl_update(int32_t key_id, const uint8_t *payload,
                                    size_t payload_len) {
    return (int64_t)blood_keyring_do_keyctl(
        BLOOD_KEYCTL_UPDATE, (long)key_id,
        payload_len > 0 ? (long)(uintptr_t)payload : 0L,
        (long)payload_len, 0L);
}

int64_t blood_keyring_keyctl_unlink(int32_t key_id, int32_t keyring_id) {
    return (int64_t)blood_keyring_do_keyctl(BLOOD_KEYCTL_UNLINK,
                                            (long)key_id, (long)keyring_id,
                                            0L, 0L);
}

int64_t blood_keyring_keyctl_revoke(int32_t key_id) {
    return (int64_t)blood_keyring_do_keyctl(BLOOD_KEYCTL_REVOKE,
                                            (long)key_id, 0L, 0L, 0L);
}

int64_t blood_keyring_keyctl_invalidate(int32_t key_id) {
    return (int64_t)blood_keyring_do_keyctl(BLOOD_KEYCTL_INVALIDATE,
                                            (long)key_id, 0L, 0L, 0L);
}

int64_t blood_keyring_keyctl_set_timeout(int32_t key_id, uint32_t seconds) {
    return (int64_t)blood_keyring_do_keyctl(BLOOD_KEYCTL_SET_TIMEOUT,
                                            (long)key_id, (long)seconds, 0L,
                                            0L);
}

int64_t blood_keyring_keyctl_describe(int32_t key_id, uint8_t *buf,
                                      size_t buf_len) {
    return (int64_t)blood_keyring_do_keyctl(
        BLOOD_KEYCTL_DESCRIBE, (long)key_id,
        buf_len > 0 ? (long)(uintptr_t)buf : 0L, (long)buf_len, 0L);
}

int64_t blood_keyring_keyctl_search(int32_t keyring_id, const uint8_t *type,
                                    size_t type_len, const uint8_t *desc,
                                    size_t desc_len, int32_t dest_keyring) {
    char type_buf[BLOOD_KEYRING_MAX_TYPE_LEN + 1];
    char desc_buf[BLOOD_KEYRING_MAX_DESC_LEN + 1];
    if (type_len == 0 ||
        blood_keyring_copy_cstr(type_buf, sizeof(type_buf), type,
                                type_len) != 0 ||
        blood_keyring_copy_cstr(desc_buf, sizeof(desc_buf), desc,
                                desc_len) != 0) {
        return -(int64_t)EINVAL;
    }
    return (int64_t)blood_keyring_do_keyctl(BLOOD_KEYCTL_SEARCH,
                                            (long)keyring_id,
                                            (long)(uintptr_t)type_buf,
                                            (long)(uintptr_t)desc_buf,
                                            (long)dest_keyring);
}

#else /* !__linux__: macOS / Windows stub — report ENOSYS everywhere. */

#define BLOOD_KEYRING_ENOSYS (-38)

int32_t blood_keyring_available(void) { return 0; }

int32_t blood_keyring_add_key(const uint8_t *type, size_t type_len,
                              const uint8_t *desc, size_t desc_len,
                              const uint8_t *payload, size_t payload_len,
                              int32_t keyring) {
    (void)type;
    (void)type_len;
    (void)desc;
    (void)desc_len;
    (void)payload;
    (void)payload_len;
    (void)keyring;
    return BLOOD_KEYRING_ENOSYS;
}

int32_t blood_keyring_request_key(const uint8_t *type, size_t type_len,
                                  const uint8_t *desc, size_t desc_len,
                                  const uint8_t *callout, size_t callout_len,
                                  int32_t dest_keyring) {
    (void)type;
    (void)type_len;
    (void)desc;
    (void)desc_len;
    (void)callout;
    (void)callout_len;
    (void)dest_keyring;
    return BLOOD_KEYRING_ENOSYS;
}

int64_t blood_keyring_keyctl_read(int32_t key_id, uint8_t *buf,
                                  size_t buf_len) {
    (void)key_id;
    (void)buf;
    (void)buf_len;
    return BLOOD_KEYRING_ENOSYS;
}

int64_t blood_keyring_keyctl_update(int32_t key_id, const uint8_t *payload,
                                    size_t payload_len) {
    (void)key_id;
    (void)payload;
    (void)payload_len;
    return BLOOD_KEYRING_ENOSYS;
}

int64_t blood_keyring_keyctl_unlink(int32_t key_id, int32_t keyring_id) {
    (void)key_id;
    (void)keyring_id;
    return BLOOD_KEYRING_ENOSYS;
}

int64_t blood_keyring_keyctl_revoke(int32_t key_id) {
    (void)key_id;
    return BLOOD_KEYRING_ENOSYS;
}

int64_t blood_keyring_keyctl_invalidate(int32_t key_id) {
    (void)key_id;
    return BLOOD_KEYRING_ENOSYS;
}

int64_t blood_keyring_keyctl_set_timeout(int32_t key_id, uint32_t seconds) {
    (void)key_id;
    (void)seconds;
    return BLOOD_KEYRING_ENOSYS;
}

int64_t blood_keyring_keyctl_describe(int32_t key_id, uint8_t *buf,
                                      size_t buf_len) {
    (void)key_id;
    (void)buf;
    (void)buf_len;
    return BLOOD_KEYRING_ENOSYS;
}

int64_t blood_keyring_keyctl_search(int32_t keyring_id, const uint8_t *type,
                                    size_t type_len, const uint8_t *desc,
                                    size_t desc_len, int32_t dest_keyring) {
    (void)keyring_id;
    (void)type;
    (void)type_len;
    (void)desc;
    (void)desc_len;
    (void)dest_keyring;
    return BLOOD_KEYRING_ENOSYS;
}

#endif /* __linux__ */
