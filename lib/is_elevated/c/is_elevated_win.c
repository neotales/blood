/* Windows implementation of the is_elevated native interface.
 *
 * ABI shared with c/is_elevated_unix.c:
 *   - blood_is_elevated_check() returns 1 when the process token is
 *     elevated, 0 when it is not, -1 when OpenProcessToken failed, -2
 *     when GetTokenInformation(TokenElevation) failed, and -3 for any
 *     other system error. On failure the Win32 error code is captured
 *     in a thread-local slot readable via
 *     blood_is_elevated_error_code().
 *   - blood_is_elevated_euid() and blood_is_elevated_uid() always
 *     return -1: Windows has no numeric user ids, so the Blood layer
 *     reports Option.None for both.
 */
#ifndef UNICODE
#define UNICODE 1
#endif
#ifndef _UNICODE
#define _UNICODE 1
#endif
#include <stdint.h>
#include <windows.h>

static _Thread_local int32_t blood_is_elevated_last_error = 0;

int32_t blood_is_elevated_check(void) {
    HANDLE token = NULL;
    TOKEN_ELEVATION elevation;
    DWORD returned = 0;
    int32_t result;

    blood_is_elevated_last_error = 0;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) {
        blood_is_elevated_last_error = (int32_t)GetLastError();
        return -1;
    }
    if (!GetTokenInformation(token, TokenElevation, &elevation,
                             sizeof(elevation), &returned)) {
        blood_is_elevated_last_error = (int32_t)GetLastError();
        result = -2;
    } else {
        result = elevation.TokenIsElevated != 0 ? 1 : 0;
    }
    CloseHandle(token);
    return result;
}

int64_t blood_is_elevated_euid(void) {
    return -1;
}

int64_t blood_is_elevated_uid(void) {
    return -1;
}

int32_t blood_is_elevated_error_code(void) {
    return blood_is_elevated_last_error;
}
