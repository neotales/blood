/* Windows implementation of the is_elevated native interface.
 * The shared ABI is declared in c/is_elevated.h: the status and the
 * Win32 error code travel in a single packed i64 return value, so there
 * is no thread-local error slot and no second FFI call to read it. */
#ifndef UNICODE
#define UNICODE 1
#endif
#ifndef _UNICODE
#define _UNICODE 1
#endif
#include "is_elevated.h"

#include <stdint.h>
#include <windows.h>

/* Captures GetLastError() cleanly. GetLastError returns an unsigned
 * DWORD; a direct cast to int32_t would wrap values >= 0x80000000 to
 * negative. ElevationError payloads are i32 for backwards compatibility
 * (standard Win32 errors are < 2^31), so values above INT32_MAX
 * saturate at INT32_MAX instead of wrapping. Call this before
 * CloseHandle so closing the token cannot clobber the captured code. */
static uint32_t blood_is_elevated_win32_error(void) {
    DWORD err = GetLastError();
    if (err > (DWORD)INT32_MAX) {
        return (uint32_t)INT32_MAX;
    }
    return (uint32_t)err;
}

int64_t blood_is_elevated_check(void) {
    HANDLE token = NULL;
    TOKEN_ELEVATION elevation = {0};
    DWORD returned = 0;
    int32_t status;
    uint32_t os_error = 0;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) {
        return blood_is_elevated_pack(-1, blood_is_elevated_win32_error());
    }
    if (!GetTokenInformation(token, TokenElevation, &elevation,
                             sizeof(elevation), &returned)) {
        os_error = blood_is_elevated_win32_error();
        status = -2;
    } else if ((size_t)returned != sizeof(elevation)) {
        /* Never read TokenIsElevated unless the whole structure was
         * written (the buffer is also zero-initialized above). */
        status = -2;
        os_error = (uint32_t)ERROR_INVALID_DATA;
    } else {
        status = elevation.TokenIsElevated != 0 ? 1 : 0;
    }
    CloseHandle(token);
    return blood_is_elevated_pack(status, os_error);
}

int64_t blood_is_elevated_euid(void) {
    return -1;
}

int64_t blood_is_elevated_uid(void) {
    return -1;
}
