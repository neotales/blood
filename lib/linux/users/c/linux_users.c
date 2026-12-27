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
 *   - The id getters return int64_t: uid_t/gid_t are unsigned
 *     32-bit on Linux, so a signed 32-bit return would wrap valid
 *     ids >= 2^31 negative. -1 is returned only by the stub branch.
 *
 * The *_r scratch buffers start at the sysconf(_SC_GETPW_R_SIZE_MAX)
 * / sysconf(_SC_GETGR_R_SIZE_MAX) suggestion clamped to
 * [1024, 16384] and double on ERANGE up to a 1 MiB cap, so large
 * LDAP/SSSD/AD records do not fail permanently. The caller's output
 * buffer is separate: BLOOD_LINUX_USERS_TOO_SMALL (-7) tells the
 * Blood side to retry with a larger buffer.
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
#define BLOOD_LINUX_USERS_TOO_SMALL (-7)
#define BLOOD_LINUX_USERS_ENOSYS (-38)
#define BLOOD_LINUX_USERS_INITIAL_BUF 4096
#define BLOOD_LINUX_USERS_MAX_BUF 1048576
#define BLOOD_LINUX_USERS_MAX_INPUT 4096
#define BLOOD_LINUX_USERS_MAX_GROUPS 65536

#if defined(__linux__)

/* Whether a *_r lookup means "no such entry" rather than a system
 * error: POSIX wants 0 + *result == NULL for a missing entry. */
static int blood_linux_users_not_found(int rc, const void *result) {
    return result == NULL && (rc == 0 || rc == ENOENT);
}

static int blood_linux_users_input_ok(const unsigned char *s, size_t len) {
    size_t i;
    if (s == NULL) {
        return len == 0;
    }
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
    char *copy;
    if (s == NULL && len > 0) {
        return NULL;
    }
    if (len == (size_t)-1) {
        return NULL;
    }
    copy = (char *)malloc(len + 1);
    if (copy == NULL) {
        return NULL;
    }
    if (len > 0) {
        memcpy(copy, s, len);
    }
    copy[len] = '\0';
    return copy;
}

static int blood_linux_users_pos_to_status(size_t pos) {
    return pos > (size_t)INT32_MAX ? BLOOD_LINUX_USERS_TOO_SMALL : (int)pos;
}

/* Appends one field, preceded by a NUL separator unless it is the
 * first field. The separator decision uses the explicit field
 * count (not *pos > 0): when the first field is empty, *pos stays
 * 0 and a position-based test would merge the first two fields. */
static int blood_linux_users_append_field(unsigned char *out, size_t out_len,
                                          size_t *pos, size_t *count,
                                          const char *field) {
    size_t len;
    size_t sep;
    if (out == NULL || pos == NULL || count == NULL || field == NULL) {
        return 0;
    }
    if (*pos > out_len) {
        return 0;
    }
    len = strlen(field);
    sep = *count > 0 ? 1 : 0;
    if (sep > out_len - *pos || len > out_len - *pos - sep) {
        return 0;
    }
    if (sep != 0) {
        out[*pos] = '\0';
        *pos += 1;
    }
    memcpy(out + *pos, field, len);
    *pos += len;
    *count += 1;
    return 1;
}

static int blood_linux_users_write_passwd(unsigned char *out, size_t out_len,
                                          const struct passwd *pw) {
    char uid_buf[32];
    char gid_buf[32];
    size_t pos = 0;
    size_t count = 0;
    snprintf(uid_buf, sizeof(uid_buf), "%llu",
             (unsigned long long)pw->pw_uid);
    snprintf(gid_buf, sizeof(gid_buf), "%llu",
             (unsigned long long)pw->pw_gid);
    if (!blood_linux_users_append_field(out, out_len, &pos, &count,
                                        pw->pw_name != NULL ? pw->pw_name : "")) {
        return BLOOD_LINUX_USERS_TOO_SMALL;
    }
    if (!blood_linux_users_append_field(out, out_len, &pos, &count, uid_buf)) {
        return BLOOD_LINUX_USERS_TOO_SMALL;
    }
    if (!blood_linux_users_append_field(out, out_len, &pos, &count, gid_buf)) {
        return BLOOD_LINUX_USERS_TOO_SMALL;
    }
    if (!blood_linux_users_append_field(out, out_len, &pos, &count,
                                        pw->pw_gecos != NULL ? pw->pw_gecos : "")) {
        return BLOOD_LINUX_USERS_TOO_SMALL;
    }
    if (!blood_linux_users_append_field(out, out_len, &pos, &count,
                                        pw->pw_dir != NULL ? pw->pw_dir : "")) {
        return BLOOD_LINUX_USERS_TOO_SMALL;
    }
    if (!blood_linux_users_append_field(out, out_len, &pos, &count,
                                        pw->pw_shell != NULL ? pw->pw_shell : "")) {
        return BLOOD_LINUX_USERS_TOO_SMALL;
    }
    return blood_linux_users_pos_to_status(pos);
}

static int blood_linux_users_write_group(unsigned char *out, size_t out_len,
                                         const struct group *gr) {
    char gid_buf[32];
    size_t pos = 0;
    size_t count = 0;
    size_t i;
    snprintf(gid_buf, sizeof(gid_buf), "%llu",
             (unsigned long long)gr->gr_gid);
    if (!blood_linux_users_append_field(out, out_len, &pos, &count,
                                        gr->gr_name != NULL ? gr->gr_name : "")) {
        return BLOOD_LINUX_USERS_TOO_SMALL;
    }
    if (!blood_linux_users_append_field(out, out_len, &pos, &count, gid_buf)) {
        return BLOOD_LINUX_USERS_TOO_SMALL;
    }
    if (gr->gr_mem != NULL) {
        for (i = 0; gr->gr_mem[i] != NULL; i++) {
            if (!blood_linux_users_append_field(out, out_len, &pos, &count,
                                                gr->gr_mem[i])) {
                return BLOOD_LINUX_USERS_TOO_SMALL;
            }
        }
    }
    return blood_linux_users_pos_to_status(pos);
}

/* Initial *_r buffer size: sysconf suggestion clamped to
 * [1024, 16384], falling back to BLOOD_LINUX_USERS_INITIAL_BUF. */
static size_t blood_linux_users_initial_buf_size(long suggested) {
    if (suggested <= 0) {
        return BLOOD_LINUX_USERS_INITIAL_BUF;
    }
    if (suggested < 1024) {
        return 1024;
    }
    if (suggested > 16384) {
        return 16384;
    }
    return (size_t)suggested;
}

static size_t blood_linux_users_initial_pw_buf_size(void) {
#if defined(_SC_GETPW_R_SIZE_MAX)
    return blood_linux_users_initial_buf_size(sysconf(_SC_GETPW_R_SIZE_MAX));
#else
    return BLOOD_LINUX_USERS_INITIAL_BUF;
#endif
}

static size_t blood_linux_users_initial_gr_buf_size(void) {
#if defined(_SC_GETGR_R_SIZE_MAX)
    return blood_linux_users_initial_buf_size(sysconf(_SC_GETGR_R_SIZE_MAX));
#else
    return BLOOD_LINUX_USERS_INITIAL_BUF;
#endif
}

/* *_r lookup helpers owning the scratch buffer: on return *buf_out is
 * malloc'd storage the record points into (caller frees), or NULL on
 * allocation failure. ERANGE doubles the buffer up to the 1 MiB cap. */
static int blood_linux_users_getpw_by_name(const char *name,
                                           struct passwd *pw, char **buf_out,
                                           struct passwd **result_out) {
    size_t size = blood_linux_users_initial_pw_buf_size();
    char *buf = NULL;
    int rc;
    *buf_out = NULL;
    *result_out = NULL;
    for (;;) {
        free(buf);
        buf = (char *)malloc(size);
        if (buf == NULL) {
            return ENOMEM;
        }
        rc = getpwnam_r(name, pw, buf, size, result_out);
        if (rc != ERANGE || size >= BLOOD_LINUX_USERS_MAX_BUF) {
            *buf_out = buf;
            return rc;
        }
        size *= 2;
        if (size > BLOOD_LINUX_USERS_MAX_BUF) {
            size = BLOOD_LINUX_USERS_MAX_BUF;
        }
    }
}

static int blood_linux_users_getpw_by_id(uid_t uid, struct passwd *pw,
                                         char **buf_out,
                                         struct passwd **result_out) {
    size_t size = blood_linux_users_initial_pw_buf_size();
    char *buf = NULL;
    int rc;
    *buf_out = NULL;
    *result_out = NULL;
    for (;;) {
        free(buf);
        buf = (char *)malloc(size);
        if (buf == NULL) {
            return ENOMEM;
        }
        rc = getpwuid_r(uid, pw, buf, size, result_out);
        if (rc != ERANGE || size >= BLOOD_LINUX_USERS_MAX_BUF) {
            *buf_out = buf;
            return rc;
        }
        size *= 2;
        if (size > BLOOD_LINUX_USERS_MAX_BUF) {
            size = BLOOD_LINUX_USERS_MAX_BUF;
        }
    }
}

static int blood_linux_users_getgr_by_name(const char *name,
                                           struct group *gr, char **buf_out,
                                           struct group **result_out) {
    size_t size = blood_linux_users_initial_gr_buf_size();
    char *buf = NULL;
    int rc;
    *buf_out = NULL;
    *result_out = NULL;
    for (;;) {
        free(buf);
        buf = (char *)malloc(size);
        if (buf == NULL) {
            return ENOMEM;
        }
        rc = getgrnam_r(name, gr, buf, size, result_out);
        if (rc != ERANGE || size >= BLOOD_LINUX_USERS_MAX_BUF) {
            *buf_out = buf;
            return rc;
        }
        size *= 2;
        if (size > BLOOD_LINUX_USERS_MAX_BUF) {
            size = BLOOD_LINUX_USERS_MAX_BUF;
        }
    }
}

static int blood_linux_users_getgr_by_id(gid_t gid, struct group *gr,
                                         char **buf_out,
                                         struct group **result_out) {
    size_t size = blood_linux_users_initial_gr_buf_size();
    char *buf = NULL;
    int rc;
    *buf_out = NULL;
    *result_out = NULL;
    for (;;) {
        free(buf);
        buf = (char *)malloc(size);
        if (buf == NULL) {
            return ENOMEM;
        }
        rc = getgrgid_r(gid, gr, buf, size, result_out);
        if (rc != ERANGE || size >= BLOOD_LINUX_USERS_MAX_BUF) {
            *buf_out = buf;
            return rc;
        }
        size *= 2;
        if (size > BLOOD_LINUX_USERS_MAX_BUF) {
            size = BLOOD_LINUX_USERS_MAX_BUF;
        }
    }
}

int32_t blood_linux_users_supported(void) { return 1; }

int64_t blood_linux_users_getuid(void) { return (int64_t)(uint32_t)getuid(); }
int64_t blood_linux_users_geteuid(void) { return (int64_t)(uint32_t)geteuid(); }
int64_t blood_linux_users_getgid(void) { return (int64_t)(uint32_t)getgid(); }
int64_t blood_linux_users_getegid(void) { return (int64_t)(uint32_t)getegid(); }

int32_t blood_linux_users_lookup_user(const unsigned char *name,
                                      size_t name_len, unsigned char *out,
                                      size_t out_len) {
    struct passwd pw;
    struct passwd *result = NULL;
    char *name_copy;
    char *buf = NULL;
    int rc;
    if (!blood_linux_users_input_ok(name, name_len) || name_len == 0) {
        return BLOOD_LINUX_USERS_NOT_FOUND;
    }
    name_copy = blood_linux_users_input_dup(name, name_len);
    if (name_copy == NULL) {
        return BLOOD_LINUX_USERS_SYSTEM_ERROR;
    }
    rc = blood_linux_users_getpw_by_name(name_copy, &pw, &buf, &result);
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
    char *buf = NULL;
    int rc;
    rc = blood_linux_users_getpw_by_id((uid_t)uid, &pw, &buf, &result);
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
    char *buf = NULL;
    int rc;
    if (!blood_linux_users_input_ok(name, name_len) || name_len == 0) {
        return BLOOD_LINUX_USERS_NOT_FOUND;
    }
    name_copy = blood_linux_users_input_dup(name, name_len);
    if (name_copy == NULL) {
        return BLOOD_LINUX_USERS_SYSTEM_ERROR;
    }
    rc = blood_linux_users_getgr_by_name(name_copy, &gr, &buf, &result);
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
    char *buf = NULL;
    int rc;
    rc = blood_linux_users_getgr_by_id((gid_t)gid, &gr, &buf, &result);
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
    char *buf = NULL;
    gid_t *groups = NULL;
    gid_t primary_gid;
    int capacity = 16;
    int ngroups = 0;
    size_t pos = 0;
    size_t count = 0;
    int i;
    int rc;

    if (!blood_linux_users_input_ok(name, name_len) || name_len == 0) {
        return BLOOD_LINUX_USERS_NOT_FOUND;
    }
    name_copy = blood_linux_users_input_dup(name, name_len);
    if (name_copy == NULL) {
        return BLOOD_LINUX_USERS_SYSTEM_ERROR;
    }
    rc = blood_linux_users_getpw_by_name(name_copy, &pw, &buf, &result);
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
     * Grow geometrically (next = max(reported, requested * 2), with a
     * pre-multiply overflow guard) so a backend that increments the
     * count by one per call cannot force quadratic realloc churn,
     * and never probe with a NULL/0 buffer. */
    for (;;) {
        int requested = capacity;
        int doubled;
        int next;
        free(groups);
        groups = (gid_t *)malloc(sizeof(gid_t) * (size_t)capacity);
        if (groups == NULL) {
            free(name_copy);
            return BLOOD_LINUX_USERS_SYSTEM_ERROR;
        }
        capacity = requested;
        rc = getgrouplist(name_copy, primary_gid, groups, &capacity);
        if (rc >= 0) {
            /* A non-conforming NSS backend reporting success with a
             * count above the requested capacity would make the
             * write loop below read past groups[requested]; reject
             * it instead of clamping. */
            if (capacity < 0 || capacity > requested) {
                free(groups);
                free(name_copy);
                return BLOOD_LINUX_USERS_SYSTEM_ERROR;
            }
            ngroups = capacity;
            break;
        }
        if (requested > BLOOD_LINUX_USERS_MAX_GROUPS / 2) {
            free(groups);
            free(name_copy);
            return BLOOD_LINUX_USERS_SYSTEM_ERROR;
        }
        doubled = requested * 2;
        next = capacity > doubled ? capacity : doubled;
        if (next > BLOOD_LINUX_USERS_MAX_GROUPS || next <= requested) {
            free(groups);
            free(name_copy);
            return BLOOD_LINUX_USERS_SYSTEM_ERROR;
        }
        capacity = next;
    }
    free(name_copy);

    /* Deduplicate gids in place (some NSS backends repeat the
     * primary gid), preserving first-seen order. */
    {
        int kept = 0;
        for (i = 0; i < ngroups; i++) {
            gid_t gid_value = groups[i];
            int j;
            int duplicate = 0;
            for (j = 0; j < kept; j++) {
                if (groups[j] == gid_value) {
                    duplicate = 1;
                    break;
                }
            }
            if (!duplicate) {
                groups[kept] = gid_value;
                kept++;
            }
        }
        ngroups = kept;
    }

    for (i = 0; i < ngroups; i++) {
        char gid_buf[32];
        snprintf(gid_buf, sizeof(gid_buf), "%llu",
                 (unsigned long long)groups[i]);
        if (!blood_linux_users_append_field(out, out_len, &pos, &count, gid_buf)) {
            free(groups);
            return BLOOD_LINUX_USERS_TOO_SMALL;
        }
    }
    free(groups);
    return blood_linux_users_pos_to_status(pos);
}

#else /* !__linux__: macOS / Windows stub branch. */

/* ENOSYS is 38 on Linux; returning the literal -38 keeps this file
 * free of <errno.h> assumptions on Windows while Blood maps it to
 * Unsupported exactly like -ENOSYS. The id getters return -1. */
int32_t blood_linux_users_supported(void) { return 0; }

int64_t blood_linux_users_getuid(void) { return -1; }
int64_t blood_linux_users_geteuid(void) { return -1; }
int64_t blood_linux_users_getgid(void) { return -1; }
int64_t blood_linux_users_getegid(void) { return -1; }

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
