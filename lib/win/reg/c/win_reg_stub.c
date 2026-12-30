/* win_reg stub for non-Windows platforms (Linux, macOS).
 *
 * The Windows Registry exists only on Windows, so every entry point here
 * reports "unsupported" and `available` reports false. The signatures
 * match c/win_reg_win.c exactly, so the Blood side links unchanged on
 * every OS.
 *
 * Status codes (shared with win_reg_win.c):
 *   0 ok, 1 unsupported, 2 not found, 3 access denied, 4 invalid key,
 *   5 invalid value, 6 type mismatch, 7 output buffer too small (the
 *   first four bytes of the output buffer then hold the required size),
 *   and negative values are -(Win32 error code) for SystemError.
 */
#include <stddef.h>
#include <stdint.h>

#define BLOOD_WIN_REG_UNSUPPORTED 1

int32_t blood_win_reg_available(void) { return 0; }

int32_t blood_win_reg_key_exists(int32_t hive_idx, const uint8_t *subkey,
                                 size_t subkey_len) {
    (void)hive_idx;
    (void)subkey;
    (void)subkey_len;
    return BLOOD_WIN_REG_UNSUPPORTED;
}

int32_t blood_win_reg_get(int32_t hive_idx, const uint8_t *subkey,
                          size_t subkey_len, const uint8_t *name,
                          size_t name_len, uint8_t *out, size_t out_cap) {
    (void)hive_idx;
    (void)subkey;
    (void)subkey_len;
    (void)name;
    (void)name_len;
    (void)out;
    (void)out_cap;
    return BLOOD_WIN_REG_UNSUPPORTED;
}

int32_t blood_win_reg_set(int32_t hive_idx, const uint8_t *subkey,
                          size_t subkey_len, const uint8_t *name,
                          size_t name_len, int32_t value_type,
                          const uint8_t *payload, size_t payload_len) {
    (void)hive_idx;
    (void)subkey;
    (void)subkey_len;
    (void)name;
    (void)name_len;
    (void)value_type;
    (void)payload;
    (void)payload_len;
    return BLOOD_WIN_REG_UNSUPPORTED;
}

int32_t blood_win_reg_delete_value(int32_t hive_idx, const uint8_t *subkey,
                                   size_t subkey_len, const uint8_t *name,
                                   size_t name_len) {
    (void)hive_idx;
    (void)subkey;
    (void)subkey_len;
    (void)name;
    (void)name_len;
    return BLOOD_WIN_REG_UNSUPPORTED;
}

int32_t blood_win_reg_delete_tree(int32_t hive_idx, const uint8_t *subkey,
                                  size_t subkey_len) {
    (void)hive_idx;
    (void)subkey;
    (void)subkey_len;
    return BLOOD_WIN_REG_UNSUPPORTED;
}

int32_t blood_win_reg_list_subkeys(int32_t hive_idx, const uint8_t *subkey,
                                   size_t subkey_len, uint8_t *out,
                                   size_t out_cap) {
    (void)hive_idx;
    (void)subkey;
    (void)subkey_len;
    (void)out;
    (void)out_cap;
    return BLOOD_WIN_REG_UNSUPPORTED;
}

int32_t blood_win_reg_list_values(int32_t hive_idx, const uint8_t *subkey,
                                  size_t subkey_len, uint8_t *out,
                                  size_t out_cap) {
    (void)hive_idx;
    (void)subkey;
    (void)subkey_len;
    (void)out;
    (void)out_cap;
    return BLOOD_WIN_REG_UNSUPPORTED;
}
