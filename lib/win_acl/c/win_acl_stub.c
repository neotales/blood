/* Unix stub for lib/win_acl: Windows ACL operations are unavailable
 * here, so every native entry point fails cleanly with the
 * unsupported-platform code (-1), which the Blood wrappers map to
 * AclError.UnsupportedPlatform. Pure-Blood SDDL helpers in the
 * package do not call this file and run on every OS. */
#include <stddef.h>

int blood_win_acl_supported(void) { return 0; }

int blood_win_acl_get_sddl(const char *path, size_t path_len, char *out,
                           size_t out_cap) {
    (void)path;
    (void)path_len;
    (void)out;
    (void)out_cap;
    return -1;
}

int blood_win_acl_set_dacl_sddl(const char *path, size_t path_len,
                                const char *sddl, size_t sddl_len,
                                int prot) {
    (void)path;
    (void)path_len;
    (void)sddl;
    (void)sddl_len;
    (void)prot;
    return -1;
}

int blood_win_acl_current_user_sid(char *out, size_t out_cap) {
    (void)out;
    (void)out_cap;
    return -1;
}
