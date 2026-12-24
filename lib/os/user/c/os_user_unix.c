/* Unix implementation of the os_user native interface (Linux and macOS).
 *
 * ABI shared with c/os_user_win.c:
 *   - Input strings arrive as (ptr, len) byte ranges, without a NUL.
 *   - Output is a sequence of fields separated by a single NUL byte
 *     (no trailing NUL), written into the caller's buffer.
 *   - The return value is the number of bytes written (>= 0) on success,
 *     or a negative status code:
 *       -1 unknown user name    -2 unknown user id
 *       -3 unknown group name   -4 unknown group id
 *       -5 system error         -6 unsupported
 *       -7 output buffer too small
 */
#if defined(__linux__)
#define _DEFAULT_SOURCE 1
#define _POSIX_C_SOURCE 200809L
#endif

#include <errno.h>
#include <grp.h>
#include <limits.h>
#include <pwd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <unistd.h>

#define BLOOD_OS_USER_OK 0
#define BLOOD_OS_USER_UNKNOWN_USER (-1)
#define BLOOD_OS_USER_UNKNOWN_USER_ID (-2)
#define BLOOD_OS_USER_UNKNOWN_GROUP (-3)
#define BLOOD_OS_USER_UNKNOWN_GROUP_ID (-4)
#define BLOOD_OS_USER_SYSTEM_ERROR (-5)
#define BLOOD_OS_USER_UNSUPPORTED (-6)
#define BLOOD_OS_USER_TOO_SMALL (-7)

#define BLOOD_OS_USER_INITIAL_BUF 4096
#define BLOOD_OS_USER_MAX_BUF 1048576
#define BLOOD_OS_USER_MAX_INPUT 4096

/* Darwin's getgrouplist takes `int *` (and an `int` base gid), not
 * `gid_t *`; Linux/glibc takes `gid_t *`. A gid_t array passed where
 * int* is expected is an incompatible-pointer-type error on macOS. */
#if defined(__APPLE__)
typedef int blood_os_user_grouplist_gid_t;
#else
typedef gid_t blood_os_user_grouplist_gid_t;
#endif

/* Whether a *_r lookup means "no such entry" rather than a system error.
 * POSIX wants 0 + *result == NULL for a missing entry, but Darwin's
 * OpenDirectory-backed variants can return an error number (ENOENT, or
 * EINVAL for an id that cannot name an account, e.g. 4294967294) with
 * *result == NULL. ERANGE (buffer too small) and other errors stay
 * system errors. */
static int blood_os_user_not_found(int rc, const void *result) {
    return result == NULL &&
           (rc == 0 || rc == ENOENT || rc == EINVAL);
}

static int blood_os_user_input_ok(const unsigned char *s, size_t len) {
    size_t i;
    if (s == NULL) {
        return len == 0;
    }
    if (len > BLOOD_OS_USER_MAX_INPUT) {
        return 0;
    }
    for (i = 0; i < len; i++) {
        if (s[i] == '\0') {
            return 0;
        }
    }
    return 1;
}

/* Copy a (ptr, len) input into a fresh NUL-terminated string. */
static char *blood_os_user_input_dup(const unsigned char *s, size_t len) {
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

static int blood_os_user_pos_to_status(size_t pos) {
    return pos > (size_t)INT_MAX ? BLOOD_OS_USER_TOO_SMALL : (int)pos;
}

static int blood_os_user_append_field_len(unsigned char *out, size_t out_len,
                                          size_t *pos, const char *field,
                                          size_t len) {
    size_t sep;
    if (out == NULL || pos == NULL || field == NULL) {
        return 0;
    }
    if (*pos > out_len) {
        return 0;
    }
    sep = *pos > 0 ? 1 : 0;
    if (sep > out_len - *pos || len > out_len - *pos - sep) {
        return 0;
    }
    if (sep != 0) {
        out[*pos] = '\0';
        *pos += 1;
    }
    memcpy(out + *pos, field, len);
    *pos += len;
    return 1;
}

static int blood_os_user_append_field(unsigned char *out, size_t out_len,
                                      size_t *pos, const char *field) {
    if (field == NULL) {
        return 0;
    }
    return blood_os_user_append_field_len(out, out_len, pos, field,
                                          strlen(field));
}

/* Write a passwd record as uid, gid, username, display name, home dir. */
static int blood_os_user_write_user(unsigned char *out, size_t out_len,
                                    const struct passwd *pw) {
    char uid_buf[32];
    char gid_buf[32];
    const char *gecos = pw->pw_gecos != NULL ? pw->pw_gecos : "";
    const char *comma;
    size_t pos = 0;
    size_t gecos_len;

    /* The display name is the gecos field up to the first comma. It is
     * written directly (no fixed-size intermediate buffer), so a long
     * gecos is never silently truncated or split mid-UTF-8-sequence;
     * instead the caller's output bound applies (TOO_SMALL). */
    comma = strchr(gecos, ',');
    gecos_len = comma != NULL ? (size_t)(comma - gecos) : strlen(gecos);

    snprintf(uid_buf, sizeof(uid_buf), "%llu",
             (unsigned long long)pw->pw_uid);
    snprintf(gid_buf, sizeof(gid_buf), "%llu",
             (unsigned long long)pw->pw_gid);

    if (!blood_os_user_append_field(out, out_len, &pos, uid_buf)) {
        return BLOOD_OS_USER_TOO_SMALL;
    }
    if (!blood_os_user_append_field(out, out_len, &pos, gid_buf)) {
        return BLOOD_OS_USER_TOO_SMALL;
    }
    if (!blood_os_user_append_field(out, out_len, &pos,
                                    pw->pw_name != NULL ? pw->pw_name : "")) {
        return BLOOD_OS_USER_TOO_SMALL;
    }
    if (!blood_os_user_append_field_len(out, out_len, &pos, gecos,
                                        gecos_len)) {
        return BLOOD_OS_USER_TOO_SMALL;
    }
    if (!blood_os_user_append_field(out, out_len, &pos,
                                    pw->pw_dir != NULL ? pw->pw_dir : "")) {
        return BLOOD_OS_USER_TOO_SMALL;
    }
    return blood_os_user_pos_to_status(pos);
}

static int blood_os_user_write_group(unsigned char *out, size_t out_len,
                                     const struct group *gr) {
    char gid_buf[32];
    size_t pos = 0;

    snprintf(gid_buf, sizeof(gid_buf), "%llu",
             (unsigned long long)gr->gr_gid);
    if (!blood_os_user_append_field(out, out_len, &pos, gid_buf)) {
        return BLOOD_OS_USER_TOO_SMALL;
    }
    if (!blood_os_user_append_field(out, out_len, &pos,
                                    gr->gr_name != NULL ? gr->gr_name : "")) {
        return BLOOD_OS_USER_TOO_SMALL;
    }
    return blood_os_user_pos_to_status(pos);
}

/* Parse a decimal uid/gid string. Returns 1 on success. */
static int blood_os_user_parse_id(const char *s, unsigned long long *value) {
    const char *p;
    unsigned long long parsed = 0;
    if (s == NULL || s[0] == '\0') {
        return 0;
    }
    for (p = s; *p != '\0'; p++) {
        unsigned int digit;
        if (*p < '0' || *p > '9') {
            return 0;
        }
        digit = (unsigned int)(*p - '0');
        if (parsed > (ULLONG_MAX - digit) / 10ULL) {
            return 0;
        }
        parsed = parsed * 10ULL + digit;
    }
    if (parsed > 4294967295ULL) {
        return 0;
    }
    *value = parsed;
    return 1;
}

/* Initial *_r buffer size: sysconf suggestion clamped to
 * [1024, 16384], falling back to BLOOD_OS_USER_INITIAL_BUF. ERANGE
 * retries double the buffer up to BLOOD_OS_USER_MAX_BUF (1 MiB), as
 * in Go's retryWithBuffer and vaeljs, so LDAP/SSSD records and large
 * groups that exceed a fixed buffer do not fail permanently. */
static size_t blood_os_user_initial_buf_size(long suggested) {
    if (suggested <= 0) {
        return BLOOD_OS_USER_INITIAL_BUF;
    }
    if (suggested < 1024) {
        return 1024;
    }
    if (suggested > 16384) {
        return 16384;
    }
    return (size_t)suggested;
}

static size_t blood_os_user_initial_pw_buf_size(void) {
#if defined(_SC_GETPW_R_SIZE_MAX)
    return blood_os_user_initial_buf_size(sysconf(_SC_GETPW_R_SIZE_MAX));
#else
    return BLOOD_OS_USER_INITIAL_BUF;
#endif
}

static size_t blood_os_user_initial_gr_buf_size(void) {
#if defined(_SC_GETGR_R_SIZE_MAX)
    return blood_os_user_initial_buf_size(sysconf(_SC_GETGR_R_SIZE_MAX));
#else
    return BLOOD_OS_USER_INITIAL_BUF;
#endif
}

/* *_r lookup helpers owning the scratch buffer: on return *buf_out is
 * malloc'd storage the record points into (caller frees), or NULL on
 * allocation failure. ERANGE doubles the buffer up to the 1 MiB cap. */
static int blood_os_user_getpw_by_name(const char *name, struct passwd *pw,
                                       char **buf_out,
                                       struct passwd **result_out) {
    size_t size = blood_os_user_initial_pw_buf_size();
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
        if (rc != ERANGE || size >= BLOOD_OS_USER_MAX_BUF) {
            *buf_out = buf;
            return rc;
        }
        size *= 2;
        if (size > BLOOD_OS_USER_MAX_BUF) {
            size = BLOOD_OS_USER_MAX_BUF;
        }
    }
}

static int blood_os_user_getpw_by_id(unsigned long long uid,
                                     struct passwd *pw, char **buf_out,
                                     struct passwd **result_out) {
    size_t size = blood_os_user_initial_pw_buf_size();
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
        rc = getpwuid_r((uid_t)uid, pw, buf, size, result_out);
        if (rc != ERANGE || size >= BLOOD_OS_USER_MAX_BUF) {
            *buf_out = buf;
            return rc;
        }
        size *= 2;
        if (size > BLOOD_OS_USER_MAX_BUF) {
            size = BLOOD_OS_USER_MAX_BUF;
        }
    }
}

static int blood_os_user_getgr_by_name(const char *name, struct group *gr,
                                       char **buf_out,
                                       struct group **result_out) {
    size_t size = blood_os_user_initial_gr_buf_size();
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
        if (rc != ERANGE || size >= BLOOD_OS_USER_MAX_BUF) {
            *buf_out = buf;
            return rc;
        }
        size *= 2;
        if (size > BLOOD_OS_USER_MAX_BUF) {
            size = BLOOD_OS_USER_MAX_BUF;
        }
    }
}

static int blood_os_user_getgr_by_id(unsigned long long gid,
                                     struct group *gr, char **buf_out,
                                     struct group **result_out) {
    size_t size = blood_os_user_initial_gr_buf_size();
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
        rc = getgrgid_r((gid_t)gid, gr, buf, size, result_out);
        if (rc != ERANGE || size >= BLOOD_OS_USER_MAX_BUF) {
            *buf_out = buf;
            return rc;
        }
        size *= 2;
        if (size > BLOOD_OS_USER_MAX_BUF) {
            size = BLOOD_OS_USER_MAX_BUF;
        }
    }
}

int blood_os_user_current(unsigned char *out, size_t out_len) {
    struct passwd pw;
    struct passwd *result = NULL;
    char *buf = NULL;
    int rc;
    rc = blood_os_user_getpw_by_id((unsigned long long)geteuid(), &pw, &buf,
                                   &result);
    if (!blood_os_user_not_found(rc, result) && rc != 0) {
        free(buf);
        return BLOOD_OS_USER_SYSTEM_ERROR;
    }
    if (result == NULL) {
        free(buf);
        return BLOOD_OS_USER_UNKNOWN_USER_ID;
    }
    rc = blood_os_user_write_user(out, out_len, &pw);
    free(buf);
    return rc;
}

int blood_os_user_lookup(const unsigned char *name, size_t name_len,
                         unsigned char *out, size_t out_len) {
    struct passwd pw;
    struct passwd *result = NULL;
    char *name_copy;
    char *buf;
    int rc;

    if (!blood_os_user_input_ok(name, name_len)) {
        return BLOOD_OS_USER_UNKNOWN_USER;
    }
    name_copy = blood_os_user_input_dup(name, name_len);
    if (name_copy == NULL) {
        return BLOOD_OS_USER_SYSTEM_ERROR;
    }
    rc = blood_os_user_getpw_by_name(name_copy, &pw, &buf, &result);
    free(name_copy);
    if (!blood_os_user_not_found(rc, result) && rc != 0) {
        free(buf);
        return BLOOD_OS_USER_SYSTEM_ERROR;
    }
    if (result == NULL) {
        free(buf);
        return BLOOD_OS_USER_UNKNOWN_USER;
    }
    rc = blood_os_user_write_user(out, out_len, &pw);
    free(buf);
    return rc;
}

int blood_os_user_lookup_id(const unsigned char *uid, size_t uid_len,
                            unsigned char *out, size_t out_len) {
    struct passwd pw;
    struct passwd *result = NULL;
    char *uid_copy;
    unsigned long long parsed;
    char *buf;
    int rc;

    if (!blood_os_user_input_ok(uid, uid_len)) {
        return BLOOD_OS_USER_UNKNOWN_USER_ID;
    }
    uid_copy = blood_os_user_input_dup(uid, uid_len);
    if (uid_copy == NULL) {
        return BLOOD_OS_USER_SYSTEM_ERROR;
    }
    if (!blood_os_user_parse_id(uid_copy, &parsed)) {
        free(uid_copy);
        return BLOOD_OS_USER_UNKNOWN_USER_ID;
    }
    free(uid_copy);
    rc = blood_os_user_getpw_by_id(parsed, &pw, &buf, &result);
    if (!blood_os_user_not_found(rc, result) && rc != 0) {
        free(buf);
        return BLOOD_OS_USER_SYSTEM_ERROR;
    }
    if (result == NULL) {
        free(buf);
        return BLOOD_OS_USER_UNKNOWN_USER_ID;
    }
    rc = blood_os_user_write_user(out, out_len, &pw);
    free(buf);
    return rc;
}

int blood_os_user_lookup_group(const unsigned char *name, size_t name_len,
                               unsigned char *out, size_t out_len) {
    struct group gr;
    struct group *result = NULL;
    char *name_copy;
    char *buf;
    int rc;

    if (!blood_os_user_input_ok(name, name_len)) {
        return BLOOD_OS_USER_UNKNOWN_GROUP;
    }
    name_copy = blood_os_user_input_dup(name, name_len);
    if (name_copy == NULL) {
        return BLOOD_OS_USER_SYSTEM_ERROR;
    }
    rc = blood_os_user_getgr_by_name(name_copy, &gr, &buf, &result);
    free(name_copy);
    if (!blood_os_user_not_found(rc, result) && rc != 0) {
        free(buf);
        return BLOOD_OS_USER_SYSTEM_ERROR;
    }
    if (result == NULL) {
        free(buf);
        return BLOOD_OS_USER_UNKNOWN_GROUP;
    }
    rc = blood_os_user_write_group(out, out_len, &gr);
    free(buf);
    return rc;
}

int blood_os_user_lookup_group_id(const unsigned char *gid, size_t gid_len,
                                  unsigned char *out, size_t out_len) {
    struct group gr;
    struct group *result = NULL;
    char *gid_copy;
    unsigned long long parsed;
    char *buf;
    int rc;

    if (!blood_os_user_input_ok(gid, gid_len)) {
        return BLOOD_OS_USER_UNKNOWN_GROUP_ID;
    }
    gid_copy = blood_os_user_input_dup(gid, gid_len);
    if (gid_copy == NULL) {
        return BLOOD_OS_USER_SYSTEM_ERROR;
    }
    if (!blood_os_user_parse_id(gid_copy, &parsed)) {
        free(gid_copy);
        return BLOOD_OS_USER_UNKNOWN_GROUP_ID;
    }
    free(gid_copy);
    rc = blood_os_user_getgr_by_id(parsed, &gr, &buf, &result);
    if (!blood_os_user_not_found(rc, result) && rc != 0) {
        free(buf);
        return BLOOD_OS_USER_SYSTEM_ERROR;
    }
    if (result == NULL) {
        free(buf);
        return BLOOD_OS_USER_UNKNOWN_GROUP_ID;
    }
    rc = blood_os_user_write_group(out, out_len, &gr);
    free(buf);
    return rc;
}

int blood_os_user_group_ids(const unsigned char *username, size_t username_len,
                            const unsigned char *uid, size_t uid_len,
                            const unsigned char *gid, size_t gid_len,
                            unsigned char *out, size_t out_len) {
    char *name_copy;
    char *gid_copy;
    unsigned long long parsed_gid = 0;
    gid_t primary_gid;
    blood_os_user_grouplist_gid_t *groups = NULL;
    int capacity = 16;
    int ngroups = 0;
    size_t pos = 0;
    int i;

    if (!blood_os_user_input_ok(username, username_len) || username_len == 0) {
        return BLOOD_OS_USER_UNKNOWN_USER;
    }
    if (!blood_os_user_input_ok(uid, uid_len) ||
        !blood_os_user_input_ok(gid, gid_len)) {
        return BLOOD_OS_USER_SYSTEM_ERROR;
    }
    name_copy = blood_os_user_input_dup(username, username_len);
    gid_copy = blood_os_user_input_dup(gid, gid_len);
    if (name_copy == NULL || gid_copy == NULL) {
        free(name_copy);
        free(gid_copy);
        return BLOOD_OS_USER_SYSTEM_ERROR;
    }

    /* Verify the username names a real account, matching the documented
     * UnknownUser contract (and the mock layer): without this check a
     * fabricated user with any decimal gid would succeed via
     * getgrouplist on Linux/macOS. The passwd entry also supplies the
     * primary gid fallback when the caller-supplied gid is unparseable. */
    {
        struct passwd pw;
        struct passwd *result = NULL;
        char *buf = NULL;
        gid_t pw_gid;
        int rc = blood_os_user_getpw_by_name(name_copy, &pw, &buf, &result);
        if (!blood_os_user_not_found(rc, result) && rc != 0) {
            free(buf);
            free(name_copy);
            free(gid_copy);
            return BLOOD_OS_USER_SYSTEM_ERROR;
        }
        if (result == NULL) {
            free(buf);
            free(name_copy);
            free(gid_copy);
            return BLOOD_OS_USER_UNKNOWN_USER;
        }
        pw_gid = pw.pw_gid;
        free(buf);
        if (blood_os_user_parse_id(gid_copy, &parsed_gid)) {
            primary_gid = (gid_t)parsed_gid;
        } else {
            primary_gid = pw_gid;
        }
    }
    free(gid_copy);

    /* getgrouplist, portably: glibc returns the group count on success
       and stores the needed size in *ngroups when it returns -1; Darwin
       returns 0 on success (storing the actual count in *ngroups) but on
       -1 leaves *ngroups unchanged. So grow by doubling whenever the
       reported size does not increase, and never probe with a NULL/0
       buffer (some libcs still write to a zero-size buffer). */
    for (;;) {
        int requested = capacity;
        int rc;
        free(groups);
        groups = (blood_os_user_grouplist_gid_t *)malloc(
            sizeof(blood_os_user_grouplist_gid_t) * (size_t)capacity);
        if (groups == NULL) {
            free(name_copy);
            return BLOOD_OS_USER_SYSTEM_ERROR;
        }
        capacity = requested;
        rc = getgrouplist(name_copy,
                          (blood_os_user_grouplist_gid_t)primary_gid,
                          groups, &capacity);
        if (rc >= 0) {
            /* A non-conforming libc reporting success with a count above
             * the requested capacity would make the write loop below read
             * past groups[requested]; reject it instead of clamping. */
            if (capacity < 0 || capacity > requested) {
                free(groups);
                free(name_copy);
                return BLOOD_OS_USER_SYSTEM_ERROR;
            }
            ngroups = capacity;
            break;
        }
        if (capacity <= requested) {
            if (requested > 1048576 / 2) {
                free(groups);
                free(name_copy);
                return BLOOD_OS_USER_SYSTEM_ERROR;
            }
            capacity = requested * 2;
        }
        if (capacity > 1048576) {
            free(groups);
            free(name_copy);
            return BLOOD_OS_USER_SYSTEM_ERROR;
        }
    }
    free(name_copy);

    /* Deduplicate gids in place (some NSS backends repeat the primary
     * gid), preserving first-seen order. */
    {
        int kept = 0;
        for (i = 0; i < ngroups; i++) {
            blood_os_user_grouplist_gid_t gid_value = groups[i];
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
                 (unsigned long long)(gid_t)groups[i]);
        if (!blood_os_user_append_field(out, out_len, &pos, gid_buf)) {
            free(groups);
            return BLOOD_OS_USER_TOO_SMALL;
        }
    }
    free(groups);
    return blood_os_user_pos_to_status(pos);
}
