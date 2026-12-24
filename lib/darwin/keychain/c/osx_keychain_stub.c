/* osx_keychain stub for non-macOS platforms (Linux, Windows).
 *
 * The macOS Keychain exists only on macOS, so every entry point here
 * reports "unsupported" and `available` reports false. The signatures
 * match c/osx_keychain_macos.c exactly, so the Blood side links unchanged
 * on every OS.
 *
 * Status codes (shared with osx_keychain_macos.c):
 *   0 ok, 1 unsupported, 2 not found, 3 duplicate item, 4 auth failed,
 *   5 interaction not allowed, 6 invalid input, 7 output buffer too small
 *   (the first four bytes of the output buffer then hold the required
 *   size), 8 protocol/decode failure, and negative values are the raw
 *   OSStatus for SystemError.
 */
#include <stddef.h>
#include <stdint.h>

#define BLOOD_OSX_KEYCHAIN_UNSUPPORTED 1

int32_t blood_osx_keychain_available(void) { return 0; }

int32_t blood_osx_keychain_get(int32_t item_class, const uint8_t *service,
                               size_t service_len, const uint8_t *account,
                               size_t account_len, uint8_t *out,
                               size_t out_cap) {
    (void)item_class;
    (void)service;
    (void)service_len;
    (void)account;
    (void)account_len;
    (void)out;
    (void)out_cap;
    return BLOOD_OSX_KEYCHAIN_UNSUPPORTED;
}

int32_t blood_osx_keychain_set(int32_t item_class, const uint8_t *service,
                               size_t service_len, const uint8_t *account,
                               size_t account_len, const uint8_t *label,
                               size_t label_len, const uint8_t *access_group,
                               size_t access_group_len,
                               const uint8_t *secret, size_t secret_len) {
    (void)item_class;
    (void)service;
    (void)service_len;
    (void)account;
    (void)account_len;
    (void)label;
    (void)label_len;
    (void)access_group;
    (void)access_group_len;
    (void)secret;
    (void)secret_len;
    return BLOOD_OSX_KEYCHAIN_UNSUPPORTED;
}

int32_t blood_osx_keychain_delete(int32_t item_class, const uint8_t *service,
                                  size_t service_len, const uint8_t *account,
                                  size_t account_len) {
    (void)item_class;
    (void)service;
    (void)service_len;
    (void)account;
    (void)account_len;
    return BLOOD_OSX_KEYCHAIN_UNSUPPORTED;
}

int32_t blood_osx_keychain_list(int32_t item_class, const uint8_t *filter,
                                size_t filter_len, uint8_t *out,
                                size_t out_cap) {
    (void)item_class;
    (void)filter;
    (void)filter_len;
    (void)out;
    (void)out_cap;
    return BLOOD_OSX_KEYCHAIN_UNSUPPORTED;
}
