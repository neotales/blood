/* keyring: Linux kernel key-retention service shim.
 *
 * On Linux this invokes the kernel syscalls directly via
 * <sys/syscall.h> (`SYS_add_key`, `SYS_request_key`, `SYS_keyctl`) —
 * no external `libkeyutils` dependency and no dynamic loading.
 * On every other platform (macOS, Windows) `__linux__` is undefined,
 * so the `#else` branch below is compiled instead and every entry
 * point returns `-ENOSYS` for the target (`-78` on macOS, `-40` on
 * Windows — matching the `std.os.ENOSYS` the Blood side maps
 * through, *not* Linux's asm-generic `-38`); `blood_keyring_available`
 * returns 0.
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
 *   - `blood_keyring_keyctl_get_keyring_id(spec, create)`,
 *     `blood_keyring_keyctl_setperm(key, perm)`, and
 *     `blood_keyring_keyctl_link(key, keyring)` expose the
 *     `KEYCTL_GET_KEYRING_ID` / `KEYCTL_SETPERM` / `KEYCTL_LINK`
 *     operations the `.User` staging sequence in `src/native.blood`
 *     needs.
 *   - `blood_keyring_host_big_endian()` returns 1 on a big-endian
 *     host, 0 otherwise; the Blood side uses it to decode
 *     host-endian `key_serial_t` values from `native_list_keyring`.
 *   - String arguments (type / description / callout) travel as
 *     `(bytes, len)` pairs; the shim copies them into NUL-terminated
 *     stack buffers and rejects embedded NULs / over-long values with
 *     `-EINVAL`. No key payload or description is ever copied into a
 *     diagnostic; failures return only the numeric errno.
 *   - Boundary guards: a `NULL` pointer with a non-zero length is
 *     rejected with `-EINVAL` before any syscall (the kernel
 *     silently treats `KEYCTL_READ` with `(NULL, len > 0)` as a size
 *     probe, and `add_key` with a `NULL` payload answers `EFAULT`);
 *     lengths above `LONG_MAX` are rejected with `-EOVERFLOW`
 *     instead of narrowing through an implementation-defined cast;
 *     serial results above `INT32_MAX` are `-EOVERFLOW`; an
 *     unexpected `errno == 0` after a failed syscall is reported as
 *     `-EIO` rather than a false success.
 *   - Errno numbers come from `<errno.h>` at compile time on the
 *     target, so the numeric values are the host kernel's own; the
 *     Blood side maps the POSIX subset through `std.os` constants
 *     (see `src/types.blood`).
 */
#if defined(__linux__) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE 1
#endif

#include <stddef.h>
#include <stdint.h>

#ifdef __linux__

#include <errno.h>
#include <limits.h>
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
#define BLOOD_KEYCTL_SETPERM 5
#define BLOOD_KEYCTL_DESCRIBE 6
#define BLOOD_KEYCTL_LINK 8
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

/* `-errno` for a failed syscall. Guards the unexpected `errno == 0`
 * (which would otherwise turn a `-1` failure into a `0` success) and
 * saturates out-of-range magnitudes to `-EIO`. */
static long blood_keyring_neg_errno_long(void) {
    int e = errno;
    if (e == 0 || e > INT_MAX) {
        return -(long)EIO;
    }
    return -(long)e;
}

static int32_t blood_keyring_neg_errno(void) {
    return (int32_t)blood_keyring_neg_errno_long();
}

/* Volatile zero loop: stack buffers holding type/description/callout
 * copies are wiped before returning so they do not linger in reused
 * stack frames. */
static void blood_keyring_secure_zero(void *ptr, size_t len) {
    volatile uint8_t *p = (volatile uint8_t *)ptr;
    size_t i;
    for (i = 0; i < len; i++) {
        p[i] = 0;
    }
}

static long blood_keyring_do_keyctl(int cmd, unsigned long arg2,
                                    unsigned long arg3, unsigned long arg4,
                                    unsigned long arg5) {
    long rc = (long)syscall(SYS_keyctl, (long)cmd, arg2, arg3, arg4, arg5);
    if (rc < 0) {
        return blood_keyring_neg_errno_long();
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
        long rc = blood_keyring_do_keyctl(
            BLOOD_KEYCTL_GET_KEYRING_ID, (unsigned long)specs[i], 0UL, 0UL,
            0UL);
        if (rc >= 0 || rc == -(long)ENOKEY) {
            return 1;
        }
    }
    return 0;
}

int32_t blood_keyring_host_big_endian(void) {
    union {
        uint32_t value;
        uint8_t bytes[4];
    } probe;
    probe.value = 0x01020304u;
    return probe.bytes[0] == 0x01 ? 1 : 0;
}

int32_t blood_keyring_add_key(const uint8_t *type, size_t type_len,
                              const uint8_t *desc, size_t desc_len,
                              const uint8_t *payload, size_t payload_len,
                              int32_t keyring) {
    char type_buf[BLOOD_KEYRING_MAX_TYPE_LEN + 1];
    char desc_buf[BLOOD_KEYRING_MAX_DESC_LEN + 1];
    const void *payload_ptr;
    long rc;
    int32_t result;
    if (type_len == 0 || desc_len == 0) {
        return -(int32_t)EINVAL;
    }
    if (payload_len > 0 && payload == NULL) {
        return -(int32_t)EINVAL;
    }
    if (blood_keyring_copy_cstr(type_buf, sizeof(type_buf), type,
                                type_len) != 0 ||
        blood_keyring_copy_cstr(desc_buf, sizeof(desc_buf), desc,
                                desc_len) != 0) {
        return -(int32_t)EINVAL;
    }
    payload_ptr = payload_len > 0 ? (const void *)payload : NULL;
    rc = (long)syscall(SYS_add_key, type_buf, desc_buf, payload_ptr,
                       (unsigned long)payload_len, (long)keyring);
    blood_keyring_secure_zero(type_buf, sizeof(type_buf));
    blood_keyring_secure_zero(desc_buf, sizeof(desc_buf));
    if (rc < 0) {
        return blood_keyring_neg_errno();
    }
    if (rc > (long)INT32_MAX) {
        return -(int32_t)EOVERFLOW;
    }
    result = (int32_t)rc;
    return result;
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
    int32_t result;
    blood_keyring_secure_zero(callout_buf, sizeof(callout_buf));
    if (type_len == 0 || desc_len == 0) {
        return -(int32_t)EINVAL;
    }
    if (blood_keyring_copy_cstr(type_buf, sizeof(type_buf), type,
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
    blood_keyring_secure_zero(type_buf, sizeof(type_buf));
    blood_keyring_secure_zero(desc_buf, sizeof(desc_buf));
    blood_keyring_secure_zero(callout_buf, sizeof(callout_buf));
    if (rc < 0) {
        return blood_keyring_neg_errno();
    }
    if (rc > (long)INT32_MAX) {
        return -(int32_t)EOVERFLOW;
    }
    result = (int32_t)rc;
    return result;
}

int64_t blood_keyring_keyctl_get_keyring_id(int32_t spec, int32_t create) {
    return (int64_t)blood_keyring_do_keyctl(
        BLOOD_KEYCTL_GET_KEYRING_ID, (unsigned long)(long)spec,
        create != 0 ? 1UL : 0UL, 0UL, 0UL);
}

int64_t blood_keyring_keyctl_setperm(int32_t key_id, uint32_t perm) {
    return (int64_t)blood_keyring_do_keyctl(
        BLOOD_KEYCTL_SETPERM, (unsigned long)(long)key_id,
        (unsigned long)perm, 0UL, 0UL);
}

int64_t blood_keyring_keyctl_link(int32_t key_id, int32_t keyring_id) {
    return (int64_t)blood_keyring_do_keyctl(
        BLOOD_KEYCTL_LINK, (unsigned long)(long)key_id,
        (unsigned long)(long)keyring_id, 0UL, 0UL);
}

int64_t blood_keyring_keyctl_read(int32_t key_id, uint8_t *buf,
                                  size_t buf_len) {
    if (buf_len > 0 && buf == NULL) {
        return -(int64_t)EINVAL;
    }
    if (buf_len > (size_t)LONG_MAX) {
        return -(int64_t)EOVERFLOW;
    }
    return (int64_t)blood_keyring_do_keyctl(
        BLOOD_KEYCTL_READ, (unsigned long)(long)key_id,
        buf_len > 0 ? (unsigned long)(uintptr_t)buf : 0UL,
        (unsigned long)buf_len, 0UL);
}

int64_t blood_keyring_keyctl_update(int32_t key_id, const uint8_t *payload,
                                    size_t payload_len) {
    if (payload_len > 0 && payload == NULL) {
        return -(int64_t)EINVAL;
    }
    if (payload_len > (size_t)LONG_MAX) {
        return -(int64_t)EOVERFLOW;
    }
    return (int64_t)blood_keyring_do_keyctl(
        BLOOD_KEYCTL_UPDATE, (unsigned long)(long)key_id,
        payload_len > 0 ? (unsigned long)(uintptr_t)payload : 0UL,
        (unsigned long)payload_len, 0UL);
}

int64_t blood_keyring_keyctl_unlink(int32_t key_id, int32_t keyring_id) {
    return (int64_t)blood_keyring_do_keyctl(
        BLOOD_KEYCTL_UNLINK, (unsigned long)(long)key_id,
        (unsigned long)(long)keyring_id, 0UL, 0UL);
}

int64_t blood_keyring_keyctl_revoke(int32_t key_id) {
    return (int64_t)blood_keyring_do_keyctl(
        BLOOD_KEYCTL_REVOKE, (unsigned long)(long)key_id, 0UL, 0UL, 0UL);
}

int64_t blood_keyring_keyctl_invalidate(int32_t key_id) {
    return (int64_t)blood_keyring_do_keyctl(
        BLOOD_KEYCTL_INVALIDATE, (unsigned long)(long)key_id, 0UL, 0UL,
        0UL);
}

int64_t blood_keyring_keyctl_set_timeout(int32_t key_id, uint32_t seconds) {
    return (int64_t)blood_keyring_do_keyctl(
        BLOOD_KEYCTL_SET_TIMEOUT, (unsigned long)(long)key_id,
        (unsigned long)seconds, 0UL, 0UL);
}

int64_t blood_keyring_keyctl_describe(int32_t key_id, uint8_t *buf,
                                      size_t buf_len) {
    if (buf_len > 0 && buf == NULL) {
        return -(int64_t)EINVAL;
    }
    if (buf_len > (size_t)LONG_MAX) {
        return -(int64_t)EOVERFLOW;
    }
    return (int64_t)blood_keyring_do_keyctl(
        BLOOD_KEYCTL_DESCRIBE, (unsigned long)(long)key_id,
        buf_len > 0 ? (unsigned long)(uintptr_t)buf : 0UL,
        (unsigned long)buf_len, 0UL);
}

int64_t blood_keyring_keyctl_search(int32_t keyring_id, const uint8_t *type,
                                    size_t type_len, const uint8_t *desc,
                                    size_t desc_len, int32_t dest_keyring) {
    char type_buf[BLOOD_KEYRING_MAX_TYPE_LEN + 1];
    char desc_buf[BLOOD_KEYRING_MAX_DESC_LEN + 1];
    int64_t rc;
    if (type_len == 0 || desc_len == 0) {
        return -(int64_t)EINVAL;
    }
    if (blood_keyring_copy_cstr(type_buf, sizeof(type_buf), type,
                                type_len) != 0 ||
        blood_keyring_copy_cstr(desc_buf, sizeof(desc_buf), desc,
                                desc_len) != 0) {
        return -(int64_t)EINVAL;
    }
    rc = (int64_t)blood_keyring_do_keyctl(
        BLOOD_KEYCTL_SEARCH, (unsigned long)(long)keyring_id,
        (unsigned long)(uintptr_t)type_buf,
        (unsigned long)(uintptr_t)desc_buf,
        (unsigned long)(long)dest_keyring);
    blood_keyring_secure_zero(type_buf, sizeof(type_buf));
    blood_keyring_secure_zero(desc_buf, sizeof(desc_buf));
    return rc;
}

#else /* !__linux__: macOS / Windows stub — report ENOSYS everywhere. */

#include <errno.h>

#ifndef ENOSYS
#define ENOSYS 38
#endif

/* Target-correct `-ENOSYS`: hardcoding Linux's `-38` here made the
 * Blood mapper (`std.os.ENOSYS`: 78 on macOS, 40 on Windows) read
 * the stub's failure as `Syscall(38)` instead of `Unsupported`. */
#define BLOOD_KEYRING_ENOSYS (-(int32_t)ENOSYS)

int32_t blood_keyring_available(void) { return 0; }

int32_t blood_keyring_host_big_endian(void) {
    union {
        uint32_t value;
        uint8_t bytes[4];
    } probe;
    probe.value = 0x01020304u;
    return probe.bytes[0] == 0x01 ? 1 : 0;
}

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

int64_t blood_keyring_keyctl_get_keyring_id(int32_t spec, int32_t create) {
    (void)spec;
    (void)create;
    return BLOOD_KEYRING_ENOSYS;
}

int64_t blood_keyring_keyctl_setperm(int32_t key_id, uint32_t perm) {
    (void)key_id;
    (void)perm;
    return BLOOD_KEYRING_ENOSYS;
}

int64_t blood_keyring_keyctl_link(int32_t key_id, int32_t keyring_id) {
    (void)key_id;
    (void)keyring_id;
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
