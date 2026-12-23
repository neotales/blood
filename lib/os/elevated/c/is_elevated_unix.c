/* Unix implementation of the is_elevated native interface (Linux and macOS).
 *
 * ABI shared with c/is_elevated_win.c:
 *   - blood_is_elevated_check() returns 1 when the process is elevated
 *     (effective uid 0), 0 when it is not, -1 when opening the process
 *     token failed (Windows only), -2 when querying the token failed
 *     (Windows only), and -3 for any other system error. On failure the
 *     operating-system error code is available from
 *     blood_is_elevated_error_code().
 *   - blood_is_elevated_euid() and blood_is_elevated_uid() return the
 *     effective / real user id, or -1 when the platform has no user ids
 *     (Windows). User ids fit in 32 bits, so the widened i64 result is
 *     never negative for a real id.
 *   - blood_is_elevated_error_code() returns the error code captured by
 *     the most recent failing check on this thread, or 0 after a
 *     successful check. On Unix there is no failing path (POSIX
 *     specifies geteuid()/getuid() never fail), so it always returns 0.
 */
#if defined(__linux__)
#define _DEFAULT_SOURCE 1
#define _POSIX_C_SOURCE 200809L
#endif

#include <stdint.h>
#include <sys/types.h>
#include <unistd.h>

int32_t blood_is_elevated_check(void) {
    return geteuid() == 0 ? 1 : 0;
}

int64_t blood_is_elevated_euid(void) {
    return (int64_t)geteuid();
}

int64_t blood_is_elevated_uid(void) {
    return (int64_t)getuid();
}

int32_t blood_is_elevated_error_code(void) {
    return 0;
}
