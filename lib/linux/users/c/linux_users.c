/* Linux user/group database shim (libc lookups).
 *
 * One file for every platform, selected by #ifdef __linux__:
 *
 *   - Linux: real implementation over <pwd.h> / <grp.h> / <unistd.h>
 *     (getuid, geteuid, getgid, getegid, getpwuid_r, getpwnam_r,
 *     getgrgid_r, getgrnam_r, getgrouplist). This is the VaelJS
 *     vael:unix/user shape (PasswdEntry/GroupEntry decoded from the
 *     reentrant libc calls) behind the Blood buffer ABI.
 *   - macOS / Windows: stub branch. supported() reports 0, the id
 *     getters return -1, and every lookup returns -ENOSYS (-38), so
 *     the Blood side links unchanged on all three CI operating
 *     systems and reports LinuxUserError.Unsupported.
 *
 * Buffer ABI (shared Blood <-> C):
 *   - Input strings arrive as (ptr, len) byte ranges, without a NUL.
 *   - Output is a sequence of fields separated by a single NUL byte
 *     (no trailing NUL), written into the caller's buffer:
 *       passwd record: name, uid, gid, gecos, home_dir, shell
 *       group record:  name, gid, member, member, ...
 *       group id list: gid, gid, ...   (decimal strings)
 *   - The return value is the number of bytes written (>= 0) on
 *     success, or a negative status code:
 *       -1  not found        -5  system error
 *       -6  unsupported      -7  output buffer too small
 *       -38 unsupported (-ENOSYS, stub branch)
 */
#if defined(__linux__)
#define _DEFAULT_SOURCE 1
#define _POSIX_C_SOURCE 200809L
#endif

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(__linux__)
#include <errno.h>
#include <grp.h>
#include <limits.h>
#include <pwd.h>
#include <sys/types.h>
#include <unistd.h>
#endif

#define BLOOD_LINUX_USERS_NOT_FOUND (-1)
#define BLOOD_LINUX_USERS_SYSTEM_ERROR (-5)
#define BLOOD_LINUX_USERS_UNSUPPORTED (-6)
#define BLOOD_LINUX_USERS_TOO_SMALL (-7)
#define BLOOD_LINUX_USERS_ENOSYS (-38)
#define BLOOD_LINUX_USERS_LOOKUP_BUF 65536
#define BLOOD_LINUX_USERS_MAX_INPUT 4096

#if defined(__linux__)

/* Whether a *_r lookup means "no such entry" rather than a system
 * error: POSIX wants 0 + *result == NULL for a missing entry. */
static int blood_linux_users_not_found(int rc, const void *result) {
    return result == NULL && (rc == 0 || rc == ENOENT);
}

static int blood_linux_users_input_ok(const unsigned char *s, size_t len) {
    size_t i;
    if (len > BLOOD_LINUX_USERS_MAX_INPUT) {
        return 0;
    }
    for (i = 0; i < len; i++) {
        if (s[i] == '\0') {
            return 0;
        }
    }
    return 1;
}

static char *blood_linux_users_input_dup(const unsigned char *s, size_t len) {
    char *copy = (char *)malloc(len + 1);
    if (copy == NULL) {
        return NULL;
    }
    if (len > 0) {
        memcpy(copy, s, len);
    }
    copy[len] = '\0';
    return copy;
}

static int blood_linux_users_append_field(unsigned char *out, size_t out_len,
                                          size_t *pos, const char *field) {
    size_t len = strlen(field);
    if (*pos + len + 1 > out_len) {
        return 0;
    }
    if (*pos > 0) {
        out[*pos] = '\0';
        *pos += 1;
    }
    memcpy(out + *pos, field, len);
    *pos += len;
    return 1;
}

static int blood_linux_users_write_passwd(unsigned char *out, size_t out_len,
                                          const struct passwd *pw) {
    char uid_buf[32];
    char gid_buf[32];
    size_t pos = 0;
    snprintf(uid_buf, sizeof(uid_buf), "%llu",
             (unsigned long long)pw->pw_uid);
    snprintf(gid_buf, sizeof(gid_buf), "%llu",
             (unsigned long long)pw->pw_gid);
    if (!blood_linux_users_append_field(out, out_len, &pos,
                                        pw->pw_name != NULL ? pw->pw_name : "")) {
        return BLOOD_LINUX_USERS_TOO_SMALL;
    }
    if (!blood_linux_users_append_field(out, out_len, &pos, uid_buf)) {
        return BLOOD_LINUX_USERS_TOO_SMALL;
    }
    if (!blood_linux_users_append_field(out, out_len, &pos, gid_buf)) {
        return BLOOD_LINUX_USERS_TOO_SMALL;
    }
    if (!blood_linux_users_append_field(out, out_len, &pos,
                                        pw->pw_gecos != NULL ? pw->pw_gecos : "")) {
        return BLOOD_LINUX_USERS_TOO_SMALL;
    }
    if (!blood_linux_users_append_field(out, out_len, &pos,
                                        pw->pw_dir != NULL ? pw->pw_dir : "")) {
        return BLOOD_LINUX_USERS_TOO_SMALL;
    }
    if (!blood_linux_users_append_field(out, out_len, &pos,
                                        pw->pw_shell != NULL ? pw->pw_shell : "")) {
        return BLOOD_LINUX_USERS_TOO_SMALL;
    }
    return (int)pos;
}

static int blood_linux_users_write_group(unsigned char *out, size_t out_len,
                                         const struct group *gr) {
    char gid_buf[32];
    size_t pos = 0;
    size_t i;
    snprintf(gid_buf, sizeof(gid_buf), "%llu",
             (unsigned long long)gr->gr_gid);
    if (!blood_linux_users_append_field(out, out_len, &pos,
                                        gr->gr_name != NULL ? gr->gr_name : "")) {
        return BLOOD_LINUX_USERS_TOO_SMALL;
    }
    if (!blood_linux_users_append_field(out, out_len, &pos, gid_buf)) {
        return BLOOD_LINUX_USERS_TOO_SMALL;
    }
    if (gr->gr_mem != NULL) {
        for (i = 0; gr->gr_mem[i] != NULL; i++) {
            if (!blood_linux_users_append_field(out, out_len, &pos,
                                                gr->gr_mem[i])) {
                return BLOOD_LINUX_USERS_TOO_SMALL;
            }
        }
    }
    return (int)pos;
}

int32_t blood_linux_users_supported(void) { return 1; }

int32_t blood_linux_users_getuid(void) { return (int32_t)getuid(); }
int32_t blood_linux_users_geteuid(void) { return (int32_t)geteuid(); }
int32_t blood_linux_users_getgid(void) { return (int32_t)getgid(); }
int32_t blood_linux_users_getegid(void) { return (int32_t)getegid(); }

int32_t blood_linux_users_lookup_user(const unsigned char *name,
                                      size_t name_len, unsigned char *out,
                                      size_t out_len) {
    struct passwd pw;
    struct passwd *result = NULL;
    char *name_copy;
    char *buf;
    int rc;
    if (!blood_linux_users_input_ok(name, name_len)) {
        return BLOOD_LINUX_USERS_NOT_FOUND;
    }
    name_copy = blood_linux_users_input_dup(name, name_len);
    buf = (char *)malloc(BLOOD_LINUX_USERS_LOOKUP_BUF);
    if (name_copy == NULL || buf == NULL) {
        free(name_copy);
        free(buf);
        return BLOOD_LINUX_USERS_SYSTEM_ERROR;
    }
    rc = getpwnam_r(name_copy, &pw, buf, BLOOD_LINUX_USERS_LOOKUP_BUF,
                    &result);
    free(name_copy);
    if (!blood_linux_users_not_found(rc, result) && rc != 0) {
        free(buf);
        return BLOOD_LINUX_USERS_SYSTEM_ERROR;
    }
    if (result == NULL) {
        free(buf);
        return BLOOD_LINUX_USERS_NOT_FOUND;
    }
    rc = blood_linux_users_write_passwd(out, out_len, &pw);
    free(buf);
    return rc;
}

int32_t blood_linux_users_lookup_user_by_uid(uint32_t uid,
                                             unsigned char *out,
                                             size_t out_len) {
    struct passwd pw;
    struct passwd *result = NULL;
    char *buf = (char *)malloc(BLOOD_LINUX_USERS_LOOKUP_BUF);
    int rc;
    if (buf == NULL) {
        return BLOOD_LINUX_USERS_SYSTEM_ERROR;
    }
    rc = getpwuid_r((uid_t)uid, &pw, buf, BLOOD_LINUX_USERS_LOOKUP_BUF,
                    &result);
    if (!blood_linux_users_not_found(rc, result) && rc != 0) {
        free(buf);
        return BLOOD_LINUX_USERS_SYSTEM_ERROR;
    }
    if (result == NULL) {
        free(buf);
        return BLOOD_LINUX_USERS_NOT_FOUND;
    }
    rc = blood_linux_users_write_passwd(out, out_len, &pw);
    free(buf);
    return rc;
}

int32_t blood_linux_users_lookup_group(const unsigned char *name,
                                       size_t name_len, unsigned char *out,
                                       size_t out_len) {
    struct group gr;
    struct group *result = NULL;
    char *name_copy;
    char *buf;
    int rc;
    if (!blood_linux_users_input_ok(name, name_len)) {
        return BLOOD_LINUX_USERS_NOT_FOUND;
    }
    name_copy = blood_linux_users_input_dup(name, name_len);
    buf = (char *)malloc(BLOOD_LINUX_USERS_LOOKUP_BUF);
    if (name_copy == NULL || buf == NULL) {
        free(name_copy);
        free(buf);
        return BLOOD_LINUX_USERS_SYSTEM_ERROR;
    }
    rc = getgrnam_r(name_copy, &gr, buf, BLOOD_LINUX_USERS_LOOKUP_BUF,
                    &result);
    free(name_copy);
    if (!blood_linux_users_not_found(rc, result) && rc != 0) {
        free(buf);
        return BLOOD_LINUX_USERS_SYSTEM_ERROR;
    }
    if (result == NULL) {
        free(buf);
        return BLOOD_LINUX_USERS_NOT_FOUND;
    }
    rc = blood_linux_users_write_group(out, out_len, &gr);
    free(buf);
    return rc;
}

int32_t blood_linux_users_lookup_group_by_gid(uint32_t gid,
                                              unsigned char *out,
                                              size_t out_len) {
    struct group gr;
    struct group *result = NULL;
    char *buf = (char *)malloc(BLOOD_LINUX_USERS_LOOKUP_BUF);
    int rc;
    if (buf == NULL) {
        return BLOOD_LINUX_USERS_SYSTEM_ERROR;
    }
    rc = getgrgid_r((gid_t)gid, &gr, buf, BLOOD_LINUX_USERS_LOOKUP_BUF,
                    &result);
    if (!blood_linux_users_not_found(rc, result) && rc != 0) {
        free(buf);
        return BLOOD_LINUX_USERS_SYSTEM_ERROR;
    }
    if (result == NULL) {
        free(buf);
        return BLOOD_LINUX_USERS_NOT_FOUND;
    }
    rc = blood_linux_users_write_group(out, out_len, &gr);
    free(buf);
    return rc;
}

int32_t blood_linux_users_user_groups(const unsigned char *name,
                                      size_t name_len, unsigned char *out,
                                      size_t out_len) {
    struct passwd pw;
    struct passwd *result = NULL;
    char *name_copy;
    char *buf;
    gid_t *groups = NULL;
    gid_t primary_gid;
    int capacity = 16;
    int ngroups = 0;
    size_t pos = 0;
    int i;
    int rc;

    if (!blood_linux_users_input_ok(name, name_len) || name_len == 0) {
        return BLOOD_LINUX_USERS_NOT_FOUND;
    }
    name_copy = blood_linux_users_input_dup(name, name_len);
    buf = (char *)malloc(BLOOD_LINUX_USERS_LOOKUP_BUF);
    if (name_copy == NULL || buf == NULL) {
        free(name_copy);
        free(buf);
        return BLOOD_LINUX_USERS_SYSTEM_ERROR;
    }
    rc = getpwnam_r(name_copy, &pw, buf, BLOOD_LINUX_USERS_LOOKUP_BUF,
                    &result);
    if (!blood_linux_users_not_found(rc, result) && rc != 0) {
        free(buf);
        free(name_copy);
        return BLOOD_LINUX_USERS_SYSTEM_ERROR;
    }
    if (result == NULL) {
        free(buf);
        free(name_copy);
        return BLOOD_LINUX_USERS_NOT_FOUND;
    }
    primary_gid = pw.pw_gid;
    free(buf);

    /* getgrouplist: on -1 glibc stores the needed size in *ngroups.
     * Grow by doubling whenever the reported size does not increase,
     * and never probe with a NULL/0 buffer. */
    for (;;) {
        int requested = capacity;
        free(groups);
        groups = (gid_t *)malloc(sizeof(gid_t) * (size_t)capacity);
        if (groups == NULL) {
            free(name_copy);
            return BLOOD_LINUX_USERS_SYSTEM_ERROR;
        }
        capacity = requested;
        rc = getgrouplist(name_copy, primary_gid, groups, &capacity);
        if (rc >= 0) {
            ngroups = capacity;
            break;
        }
        if (capacity <= requested) {
            capacity = requested * 2;
        }
        if (capacity > 1048576) {
            free(groups);
            free(name_copy);
            return BLOOD_LINUX_USERS_SYSTEM_ERROR;
        }
    }
    free(name_copy);

    for (i = 0; i < ngroups; i++) {
        char gid_buf[32];
        snprintf(gid_buf, sizeof(gid_buf), "%llu",
                 (unsigned long long)groups[i]);
        if (!blood_linux_users_append_field(out, out_len, &pos, gid_buf)) {
            free(groups);
            return BLOOD_LINUX_USERS_TOO_SMALL;
        }
    }
    free(groups);
    return (int)pos;
}

#else /* !__linux__: macOS / Windows stub branch. */

/* ENOSYS is 38 on Linux; returning the literal -38 keeps this file
 * free of <errno.h> assumptions on Windows while Blood maps it to
 * Unsupported exactly like -ENOSYS. The id getters return -1. */
int32_t blood_linux_users_supported(void) { return 0; }

int32_t blood_linux_users_getuid(void) { return -1; }
int32_t blood_linux_users_geteuid(void) { return -1; }
int32_t blood_linux_users_getgid(void) { return -1; }
int32_t blood_linux_users_getegid(void) { return -1; }

int32_t blood_linux_users_lookup_user(const unsigned char *name,
                                      size_t name_len, unsigned char *out,
                                      size_t out_len) {
    (void)name;
    (void)name_len;
    (void)out;
    (void)out_len;
    return BLOOD_LINUX_USERS_ENOSYS;
}

int32_t blood_linux_users_lookup_user_by_uid(uint32_t uid,
                                             unsigned char *out,
                                             size_t out_len) {
    (void)uid;
    (void)out;
    (void)out_len;
    return BLOOD_LINUX_USERS_ENOSYS;
}

int32_t blood_linux_users_lookup_group(const unsigned char *name,
                                       size_t name_len, unsigned char *out,
                                       size_t out_len) {
    (void)name;
    (void)name_len;
    (void)out;
    (void)out_len;
    return BLOOD_LINUX_USERS_ENOSYS;
}

int32_t blood_linux_users_lookup_group_by_gid(uint32_t gid,
                                              unsigned char *out,
                                              size_t out_len) {
    (void)gid;
    (void)out;
    (void)out_len;
    return BLOOD_LINUX_USERS_ENOSYS;
}

int32_t blood_linux_users_user_groups(const unsigned char *name,
                                      size_t name_len, unsigned char *out,
                                      size_t out_len) {
    (void)name;
    (void)name_len;
    (void)out;
    (void)out_len;
    return BLOOD_LINUX_USERS_ENOSYS;
}

#endif /* __linux__ */
