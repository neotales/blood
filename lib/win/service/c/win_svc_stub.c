/* win_svc stub for non-Windows platforms (Linux, macOS).
 *
 * The Windows Service Control Manager exists only on Windows, so every
 * entry point here reports "unsupported" and `available` reports false.
 * The signatures match c/win_svc_win.c exactly, so the Blood side links
 * unchanged on every OS.
 *
 * Status codes (shared with win_svc_win.c):
 *   0 ok, 1 unsupported, 2 not found, 3 already exists, 4 access denied,
 *   5 invalid state, 6 invalid name, 7 output buffer too small (the first
 *   four bytes of the output buffer then hold the required size), and
 *   negative values are -(Win32 error code) for SystemError.
 */
#include <stddef.h>
#include <stdint.h>

#define BLOOD_WIN_SVC_UNSUPPORTED 1

int32_t blood_win_svc_available(void) { return 0; }

int32_t blood_win_svc_install(const uint8_t *name, size_t name_len,
                              const uint8_t *display_name,
                              size_t display_len,
                              const uint8_t *binary_path, size_t binary_len,
                              const uint8_t *description,
                              size_t description_len, int32_t start_type,
                              const uint8_t *account, size_t account_len) {
    (void)name;
    (void)name_len;
    (void)display_name;
    (void)display_len;
    (void)binary_path;
    (void)binary_len;
    (void)description;
    (void)description_len;
    (void)start_type;
    (void)account;
    (void)account_len;
    return BLOOD_WIN_SVC_UNSUPPORTED;
}

int32_t blood_win_svc_remove(const uint8_t *name, size_t name_len) {
    (void)name;
    (void)name_len;
    return BLOOD_WIN_SVC_UNSUPPORTED;
}

int32_t blood_win_svc_start(const uint8_t *name, size_t name_len) {
    (void)name;
    (void)name_len;
    return BLOOD_WIN_SVC_UNSUPPORTED;
}

int32_t blood_win_svc_stop(const uint8_t *name, size_t name_len) {
    (void)name;
    (void)name_len;
    return BLOOD_WIN_SVC_UNSUPPORTED;
}

int32_t blood_win_svc_query(const uint8_t *name, size_t name_len,
                            uint8_t *out, size_t out_cap) {
    (void)name;
    (void)name_len;
    (void)out;
    (void)out_cap;
    return BLOOD_WIN_SVC_UNSUPPORTED;
}

int32_t blood_win_svc_list(uint8_t *out, size_t out_cap) {
    (void)out;
    (void)out_cap;
    return BLOOD_WIN_SVC_UNSUPPORTED;
}
