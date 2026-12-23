/* win_acct stub for non-Windows platforms (Linux, macOS).
 *
 * Windows local accounts exist only on Windows, so every entry point
 * here reports "unsupported" and `available` reports false. The
 * signatures match c/win_acct_win.c exactly, so the Blood side links
 * unchanged on every OS.
 *
 * Status codes (shared with win_acct_win.c):
 *   0 ok, 1 unsupported, 2 already exists, 3 not found, 4 access denied,
 *   5 invalid name, 6 password policy violation, 7 output buffer too
 *   small (the first four bytes of the output buffer then hold the
 *   required size), and negative values are -(Win32/NetApi error code)
 *   for SystemError.
 */
#include <stddef.h>
#include <stdint.h>

#define BLOOD_WIN_ACCT_UNSUPPORTED 1

int32_t blood_win_acct_available(void) { return 0; }

int32_t blood_win_acct_list_users(uint8_t *out, size_t out_cap) {
    (void)out;
    (void)out_cap;
    return BLOOD_WIN_ACCT_UNSUPPORTED;
}

int32_t blood_win_acct_create_user(const uint8_t *name, size_t name_len,
                                   const uint8_t *password,
                                   size_t password_len,
                                   const uint8_t *full_name,
                                   size_t full_name_len,
                                   const uint8_t *comment,
                                   size_t comment_len, int32_t disabled) {
    (void)name;
    (void)name_len;
    (void)password;
    (void)password_len;
    (void)full_name;
    (void)full_name_len;
    (void)comment;
    (void)comment_len;
    (void)disabled;
    return BLOOD_WIN_ACCT_UNSUPPORTED;
}

int32_t blood_win_acct_delete_user(const uint8_t *name, size_t name_len) {
    (void)name;
    (void)name_len;
    return BLOOD_WIN_ACCT_UNSUPPORTED;
}

int32_t blood_win_acct_list_groups(uint8_t *out, size_t out_cap) {
    (void)out;
    (void)out_cap;
    return BLOOD_WIN_ACCT_UNSUPPORTED;
}

int32_t blood_win_acct_create_group(const uint8_t *name, size_t name_len,
                                    const uint8_t *comment,
                                    size_t comment_len) {
    (void)name;
    (void)name_len;
    (void)comment;
    (void)comment_len;
    return BLOOD_WIN_ACCT_UNSUPPORTED;
}

int32_t blood_win_acct_delete_group(const uint8_t *name, size_t name_len) {
    (void)name;
    (void)name_len;
    return BLOOD_WIN_ACCT_UNSUPPORTED;
}

int32_t blood_win_acct_add_group_member(const uint8_t *group,
                                        size_t group_len,
                                        const uint8_t *member,
                                        size_t member_len) {
    (void)group;
    (void)group_len;
    (void)member;
    (void)member_len;
    return BLOOD_WIN_ACCT_UNSUPPORTED;
}

int32_t blood_win_acct_remove_group_member(const uint8_t *group,
                                           size_t group_len,
                                           const uint8_t *member,
                                           size_t member_len) {
    (void)group;
    (void)group_len;
    (void)member;
    (void)member_len;
    return BLOOD_WIN_ACCT_UNSUPPORTED;
}

int32_t blood_win_acct_list_group_members(const uint8_t *group,
                                          size_t group_len, uint8_t *out,
                                          size_t out_cap) {
    (void)group;
    (void)group_len;
    (void)out;
    (void)out_cap;
    return BLOOD_WIN_ACCT_UNSUPPORTED;
}
