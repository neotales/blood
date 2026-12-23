/* libsecret stub for non-Linux platforms (macOS, Windows).
 *
 * The Secret Service API (libsecret / GNOME Keyring / KWallet) exists
 * only on Linux, so every entry point here reports "unsupported" and
 * `available` reports false. The signatures match c/libsecret_linux.c
 * exactly, so the Blood side links unchanged on every OS.
 *
 * Status codes (shared with libsecret_linux.c):
 *   0 ok, 1 unsupported, 2 library unavailable, 3 daemon unavailable,
 *   4 not found, 5 access denied, 6 invalid attribute, 7 locked,
 *   8 output buffer too small (the first four bytes of the output
 *   buffer then hold the required size), 9 clear matched nothing,
 *   negative values are -(system/GError code) for SystemError.
 */
#include <stddef.h>
#include <stdint.h>

#define BLOOD_LIBSECRET_UNSUPPORTED 1

int32_t blood_libsecret_available(void) { return 0; }

int32_t blood_libsecret_store(const uint8_t *packed, size_t packed_len) {
    (void)packed;
    (void)packed_len;
    return BLOOD_LIBSECRET_UNSUPPORTED;
}

int32_t blood_libsecret_lookup(const uint8_t *packed, size_t packed_len,
                               uint8_t *out, size_t out_cap) {
    (void)packed;
    (void)packed_len;
    (void)out;
    (void)out_cap;
    return BLOOD_LIBSECRET_UNSUPPORTED;
}

int32_t blood_libsecret_clear(const uint8_t *packed, size_t packed_len) {
    (void)packed;
    (void)packed_len;
    return BLOOD_LIBSECRET_UNSUPPORTED;
}

int32_t blood_libsecret_search(const uint8_t *packed, size_t packed_len,
                               uint8_t *out, size_t out_cap) {
    (void)packed;
    (void)packed_len;
    (void)out;
    (void)out_cap;
    return BLOOD_LIBSECRET_UNSUPPORTED;
}
