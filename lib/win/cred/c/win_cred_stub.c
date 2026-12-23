/* win_cred stub for non-Windows platforms (Linux, macOS).
 *
 * The Windows Credential Manager exists only on Windows, so every entry
 * point here reports "unsupported" and `available` reports false. The
 * signatures match c/win_cred_win.c exactly, so the Blood side links
 * unchanged on every OS.
 *
 * Status codes (shared with win_cred_win.c):
 *   0 ok, 1 unsupported, 2 not found, 3 access denied, 4 invalid target,
 *   5 payload too large, 6 locked, 7 output buffer too small (the first
 *   four bytes of the output buffer then hold the required size), and
 *   negative values are -(Win32 error code) for SystemError.
 */
#include <stddef.h>
#include <stdint.h>

#define BLOOD_WIN_CRED_UNSUPPORTED 1

int32_t blood_win_cred_available(void) { return 0; }

int32_t blood_win_cred_read(const uint8_t *target, size_t target_len,
                            int32_t cred_type, uint8_t *out, size_t out_cap) {
    (void)target;
    (void)target_len;
    (void)cred_type;
    (void)out;
    (void)out_cap;
    return BLOOD_WIN_CRED_UNSUPPORTED;
}

int32_t blood_win_cred_write(const uint8_t *target, size_t target_len,
                             const uint8_t *user_name, size_t user_len,
                             const uint8_t *comment, size_t comment_len,
                             const uint8_t *secret, size_t secret_len,
                             int32_t cred_type, int32_t persist) {
    (void)target;
    (void)target_len;
    (void)user_name;
    (void)user_len;
    (void)comment;
    (void)comment_len;
    (void)secret;
    (void)secret_len;
    (void)cred_type;
    (void)persist;
    return BLOOD_WIN_CRED_UNSUPPORTED;
}

int32_t blood_win_cred_delete(const uint8_t *target, size_t target_len,
                              int32_t cred_type) {
    (void)target;
    (void)target_len;
    (void)cred_type;
    return BLOOD_WIN_CRED_UNSUPPORTED;
}

int32_t blood_win_cred_enumerate(const uint8_t *filter, size_t filter_len,
                                 uint8_t *out, size_t out_cap) {
    (void)filter;
    (void)filter_len;
    (void)out;
    (void)out_cap;
    return BLOOD_WIN_CRED_UNSUPPORTED;
}
