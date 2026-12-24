/* Shared ABI for the is_elevated native interface (Unix and Windows).
 *
 * Both shims (c/is_elevated_unix.c and c/is_elevated_win.c) include this
 * header, so Unix and Windows signatures are compiler-verified to match
 * (for example under gcc -Wstrict-prototypes -Wmissing-prototypes).
 *
 *   - blood_is_elevated_check() returns a packed i64 in a single call:
 *     the low 32 bits are the status as an i32 bit pattern (1 when the
 *     process is elevated, 0 when it is not, -1 when opening the process
 *     token failed on Windows, -2 when querying the token failed on
 *     Windows), and the high 32 bits are the operating-system error code
 *     as a u32 bit pattern (0 on success and always 0 on the Unix success
 *     path, where geteuid()/getuid() never fail). Packing status and
 *     error into one return value replaces the former two-call
 *     thread-local error slot, so no iteration across FFI calls (under a
 *     shareable service) can observe another call's error.
 *   - blood_is_elevated_euid() and blood_is_elevated_uid() return the
 *     effective / real user id, or -1 when the platform has no user ids
 *     (Windows). User ids fit in 32 bits, so the widened i64 result is
 *     never negative for a real id.
 */
#ifndef NEOTALES_OS_IS_ELEVATED_H
#define NEOTALES_OS_IS_ELEVATED_H

#include <stdint.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

int64_t blood_is_elevated_check(void);
int64_t blood_is_elevated_euid(void);
int64_t blood_is_elevated_uid(void);

/* Packs a status and an operating-system error code into the single
 * i64 returned by blood_is_elevated_check(). The bit copy via memcpy
 * avoids any implementation-defined signed conversion. */
static inline int64_t blood_is_elevated_pack(int32_t status,
                                              uint32_t os_error) {
    uint64_t packed =
        ((uint64_t)os_error << 32) | (uint64_t)(uint32_t)status;
    int64_t result = 0;
    memcpy(&result, &packed, sizeof(result));
    return result;
}

#ifdef __cplusplus
}
#endif

#endif /* NEOTALES_OS_IS_ELEVATED_H */
