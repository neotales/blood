/* libsecret: Linux Secret Service backend via runtime dlopen.
 *
 * This shim intentionally includes NO libsecret/GLib headers and links
 * only against libdl (`-ldl`). At runtime it dlopen()s
 * "libsecret-1.so.0" (plus its GLib/GObject companions) and resolves
 * every entry point with dlsym(), so this file compiles on runners
 * where libsecret-1-dev (or even the GLib development files) is not
 * installed, while still invoking the real library whenever it is
 * present:
 *
 *   secret_password_storev_binary_sync  (binary sibling of
 *                                        secret_password_store_sync)
 *   secret_password_lookupv_binary_sync (binary sibling of
 *                                        secret_password_lookup_sync)
 *   secret_password_clearv_sync         (secret_password_clear_sync)
 *   secret_service_get_sync + secret_service_search_sync
 *   secret_password_free semantics: looked-up secrets arrive as
 *   SecretValue objects and are released with secret_value_unref
 *   (the owning SecretValue is never handed to the caller).
 *
 * Binary (_binary) variants are used because Blood secrets are
 * Vec<u8> and may contain NUL bytes, which the text *_sync password
 * APIs would truncate.
 *
 * Wire format (all integers little-endian u32, field(x) = u32 len |
 * len raw bytes):
 *
 *   input schema prelude (every operation):
 *     field(schema_name) u32 attr_name_count field(name)*
 *   store:  prelude field(collection) field(label)
 *           u32 attr_count (field(key) field(value))*
 *           field(secret)                      -- raw bytes, may be binary
 *   lookup/clear/search:
 *           prelude u32 attr_count (field(key) field(value))*
 *   lookup output:  u32 total_len | u32 secret_len | secret bytes
 *   search output:  u32 total_len | u32 count |
 *                   per item: field(collection) field(label)
 *                             u32 attr_count (field(key) field(value))*
 *
 * If an output buffer is too small the shim returns status 8 and
 * stores the required total length in the first four bytes, so Blood
 * can retry with a right-sized buffer.
 *
 * Status codes: 0 ok, 1 unsupported, 2 library unavailable,
 * 3 daemon unavailable, 4 not found, 5 access denied, 6 invalid
 * attribute, 7 locked, 8 buffer too small, 9 clear matched nothing,
 * negative = -(GError/system code) for SecretError.SystemError.
 *
 * No secret byte is ever copied into a diagnostic; error paths return
 * only the numeric status (GError messages are inspected for class
 * keywords such as "IsLocked" but never forwarded to Blood).
 */
#define _GNU_SOURCE
#include <dlfcn.h>

#include <errno.h>
#include <pthread.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* ------------------------------------------------------------------ */
/* Status codes                                                        */
/* ------------------------------------------------------------------ */
#define ST_OK 0
#define ST_UNSUPPORTED 1
#define ST_NO_LIBRARY 2
#define ST_NO_DAEMON 3
#define ST_NOT_FOUND 4
#define ST_ACCESS_DENIED 5
#define ST_INVALID 6
#define ST_LOCKED 7
#define ST_BUFFER_TOO_SMALL 8
#define ST_NO_MATCH 9

/* Caps guarding against a corrupt/hostile packed input. */
#define MAX_SCHEMA_NAMES 512u
#define MAX_ATTRIBUTES 512u

/* SECRET_SERVICE_LOAD_COLLECTIONS (1 << 2). */
#define SECRET_SERVICE_LOAD_COLLECTIONS_FLAGS 4
/* SECRET_SEARCH_ALL (1 << 1): search every collection, never prompt
 * to unlock (headless-safe). */
#define SECRET_SEARCH_ALL_FLAGS 2
/* SECRET_SCHEMA_ATTRIBUTE_STRING = 0, SECRET_SCHEMA_NONE = 0. */
/* SecretError codes (secret-types.h). */
#define SECRET_ERROR_IS_LOCKED_CODE 2
#define SECRET_ERROR_NO_SUCH_OBJECT_CODE 3
#define SECRET_ERROR_NO_MATCHING_ATTRIBUTE_CODE 7

/* ------------------------------------------------------------------ */
/* Opaque GLib/libsecret types (no headers: see file comment)          */
/* ------------------------------------------------------------------ */
typedef struct {
    uint32_t domain; /* GQuark */
    int32_t code;
    char *message;
} blood_gerror_t;

typedef struct blood_glist {
    void *data;
    struct blood_glist *next;
    struct blood_glist *prev;
} blood_glist_t;

typedef unsigned int (*blood_hash_fn)(const void *);
typedef int (*blood_equal_fn)(const void *, const void *);
typedef void (*blood_destroy_fn)(void *);

typedef void *(*fn_hash_new_full)(blood_hash_fn, blood_equal_fn,
                                  blood_destroy_fn, blood_destroy_fn);
typedef void (*fn_hash_insert)(void *, void *, void *);
typedef void (*fn_hash_unref)(void *);
typedef blood_glist_t *(*fn_hash_get_keys)(void *);
typedef void *(*fn_hash_lookup)(void *, const void *);
typedef void (*fn_g_free)(void *);
typedef void (*fn_g_object_unref)(void *);
typedef void (*fn_g_object_get)(void *, const char *, ...);
typedef void (*fn_g_list_free)(blood_glist_t *);
typedef void (*fn_g_list_free_full)(blood_glist_t *, blood_destroy_fn);
typedef void (*fn_g_error_free)(blood_gerror_t *);
typedef const char *(*fn_g_quark_to_string)(uint32_t);
typedef unsigned int (*fn_g_str_hash)(const void *);
typedef int (*fn_g_str_equal)(const void *, const void *);

typedef void *(*fn_schema_newv)(const char *, int32_t, void *);
typedef void (*fn_schema_unref)(void *);
typedef int (*fn_storev_binary)(void *, void *, const char *, const char *,
                                void *, void *, blood_gerror_t **);
typedef void *(*fn_lookupv_binary)(void *, void *, void *,
                                   blood_gerror_t **);
typedef int (*fn_clearv)(void *, void *, void *, blood_gerror_t **);
typedef void *(*fn_service_get_sync)(int32_t, void *, blood_gerror_t **);
typedef blood_glist_t *(*fn_service_search_sync)(void *, void *, void *,
                                                 int32_t, void *,
                                                 blood_gerror_t **);
typedef blood_glist_t *(*fn_service_get_collections)(void *);
typedef char *(*fn_collection_label)(void *);
typedef char *(*fn_item_label)(void *);
typedef void *(*fn_item_attributes)(void *);
/* secret_value_new's length is a gssize (signed ptrdiff_t): a size_t
 * past PTRDIFF_MAX would wrap negative, and libsecret would then scan
 * the buffer as a NUL-terminated string. */
typedef void *(*fn_value_new)(const char *, ptrdiff_t, const char *);
typedef const char *(*fn_value_get)(void *, size_t *);
typedef void (*fn_value_unref)(void *);
typedef uint32_t (*fn_secret_error_quark)(void);
typedef uint32_t (*fn_g_io_error_quark)(void);
typedef uint32_t (*fn_g_dbus_error_quark)(void);
typedef void *(*fn_cancellable_new)(void);
typedef void (*fn_cancellable_cancel)(void *);

static fn_hash_new_full p_hash_new_full;
static fn_hash_insert p_hash_insert;
static fn_hash_unref p_hash_unref;
static fn_hash_get_keys p_hash_get_keys;
static fn_hash_lookup p_hash_lookup;
static fn_g_free p_g_free;
static fn_g_object_unref p_g_object_unref;
static fn_g_object_get p_g_object_get;
static fn_g_list_free p_g_list_free;
static fn_g_list_free_full p_g_list_free_full;
static fn_g_error_free p_g_error_free;
static fn_g_quark_to_string p_g_quark_to_string;
static fn_g_str_hash p_g_str_hash;
static fn_g_str_equal p_g_str_equal;

static fn_schema_newv p_schema_newv;
static fn_schema_unref p_schema_unref;
static fn_storev_binary p_storev_binary;
static fn_lookupv_binary p_lookupv_binary;
static fn_clearv p_clearv;
static fn_service_get_sync p_service_get_sync;
static fn_service_search_sync p_service_search_sync;
static fn_service_get_collections p_service_get_collections;
static fn_collection_label p_collection_label;
static fn_item_label p_item_label;
static fn_item_attributes p_item_attributes;
static fn_value_new p_value_new;
static fn_value_get p_value_get;
static fn_value_unref p_value_unref;
static fn_secret_error_quark p_secret_error_quark;
static fn_g_io_error_quark p_g_io_error_quark;
static fn_g_dbus_error_quark p_g_dbus_error_quark;
static fn_cancellable_new p_cancellable_new;
static fn_cancellable_cancel p_cancellable_cancel;

static int g_loaded;
static pthread_once_t g_load_once = PTHREAD_ONCE_INIT;

static void *sym_from(void *handle, const char *name) {
    void *p = NULL;
    if (handle != NULL) {
        p = dlsym(handle, name);
    }
    if (p == NULL) {
        p = dlsym(RTLD_DEFAULT, name);
    }
    return p;
}

/* Loads libsecret-1.so.0 (and its GLib companions) exactly once per
 * process. The handles are intentionally never dlclose()d: libsecret
 * services are process-wide singletons, and unloading would leave
 * dangling state in GLib. Returns 1 when every needed symbol resolved. */
static void load_once(void) {
    void *h_secret;
    void *h_glib;
    void *h_gobject;
    void *h_gio;

    h_secret = dlopen("libsecret-1.so.0", RTLD_LAZY | RTLD_LOCAL);
    if (h_secret == NULL) {
        return;
    }
    h_glib = dlopen("libglib-2.0.so.0", RTLD_LAZY | RTLD_LOCAL);
    h_gobject = dlopen("libgobject-2.0.so.0", RTLD_LAZY | RTLD_LOCAL);
    h_gio = dlopen("libgio-2.0.so.0", RTLD_LAZY | RTLD_LOCAL);

/* ISO C forbids converting between function pointers and void*, so
 * RESOLVE transfers the dlsym result with memcpy instead of a cast. */
#define RESOLVE(target, handle, name)                                     \
    do {                                                                  \
        void *sym_ = sym_from((handle), (name));                          \
        memcpy(&(target), &sym_, sizeof(target));                         \
    } while (0)

    RESOLVE(p_hash_new_full, h_glib, "g_hash_table_new_full");
    RESOLVE(p_hash_insert, h_glib, "g_hash_table_insert");
    RESOLVE(p_hash_unref, h_glib, "g_hash_table_unref");
    RESOLVE(p_hash_get_keys, h_glib, "g_hash_table_get_keys");
    RESOLVE(p_hash_lookup, h_glib, "g_hash_table_lookup");
    RESOLVE(p_g_free, h_glib, "g_free");
    RESOLVE(p_g_list_free, h_glib, "g_list_free");
    RESOLVE(p_g_list_free_full, h_glib, "g_list_free_full");
    RESOLVE(p_g_error_free, h_glib, "g_error_free");
    RESOLVE(p_g_quark_to_string, h_glib, "g_quark_to_string");
    RESOLVE(p_g_str_hash, h_glib, "g_str_hash");
    RESOLVE(p_g_str_equal, h_glib, "g_str_equal");
    RESOLVE(p_g_object_unref, h_gobject, "g_object_unref");
    RESOLVE(p_g_object_get, h_gobject, "g_object_get");

    RESOLVE(p_schema_newv, h_secret, "secret_schema_newv");
    RESOLVE(p_schema_unref, h_secret, "secret_schema_unref");
    RESOLVE(p_storev_binary, h_secret, "secret_password_storev_binary_sync");
    RESOLVE(p_lookupv_binary, h_secret,
            "secret_password_lookupv_binary_sync");
    RESOLVE(p_clearv, h_secret, "secret_password_clearv_sync");
    RESOLVE(p_service_get_sync, h_secret, "secret_service_get_sync");
    RESOLVE(p_service_search_sync, h_secret, "secret_service_search_sync");
    RESOLVE(p_service_get_collections, h_secret,
            "secret_service_get_collections");
    RESOLVE(p_collection_label, h_secret, "secret_collection_get_label");
    RESOLVE(p_item_label, h_secret, "secret_item_get_label");
    RESOLVE(p_item_attributes, h_secret, "secret_item_get_attributes");
    RESOLVE(p_value_new, h_secret, "secret_value_new");
    RESOLVE(p_value_get, h_secret, "secret_value_get");
    RESOLVE(p_value_unref, h_secret, "secret_value_unref");
    RESOLVE(p_secret_error_quark, h_secret, "secret_error_get_quark");
    /* Optional GIO symbols: error mapping and the cancellable deadline
     * degrade gracefully (message heuristics / no timeout) when absent. */
    RESOLVE(p_g_io_error_quark, h_gio, "g_io_error_quark");
    RESOLVE(p_g_dbus_error_quark, h_gio, "g_dbus_error_quark");
    RESOLVE(p_cancellable_new, h_gio, "g_cancellable_new");
    RESOLVE(p_cancellable_cancel, h_gio, "g_cancellable_cancel");

#undef RESOLVE

    if (p_hash_new_full == NULL || p_hash_insert == NULL ||
        p_hash_unref == NULL || p_hash_get_keys == NULL ||
        p_hash_lookup == NULL || p_g_free == NULL ||
        p_g_object_unref == NULL || p_g_object_get == NULL ||
        p_g_list_free == NULL || p_g_list_free_full == NULL ||
        p_g_error_free == NULL ||
        p_g_str_hash == NULL || p_g_str_equal == NULL ||
        p_schema_newv == NULL || p_schema_unref == NULL ||
        p_storev_binary == NULL || p_lookupv_binary == NULL ||
        p_clearv == NULL || p_service_get_sync == NULL ||
        p_service_search_sync == NULL || p_value_new == NULL ||
        p_value_get == NULL || p_value_unref == NULL) {
        return;
    }
    /* Optional (search-only) symbols may be absent on very old
     * libsecret builds; g_loaded still counts as usable and search
     * degrades to collection "default" / empty labels. */
    g_loaded = 1;
}

/* One-time loading under pthread_once: concurrent first calls from
 * several threads must all observe the fully initialized table. */
static int ensure_loaded(void) {
    pthread_once(&g_load_once, load_once);
    return g_loaded;
}

static int dbus_env_present(void) {
    const char *env = getenv("DBUS_SESSION_BUS_ADDRESS");
    return env != NULL && env[0] != '\0';
}

static int contains_ci(const char *haystack, const char *needle) {
    /* ASCII case-insensitive substring test for GError/D-Bus class
     * keywords ("IsLocked", "AccessDenied", ...). Messages are only
     * inspected, never forwarded. */
    size_t nlen = strlen(needle);
    size_t i;
    if (haystack == NULL || nlen == 0) {
        return 0;
    }
    for (i = 0; haystack[i] != '\0'; i++) {
        size_t j = 0;
        while (j < nlen && haystack[i + j] != '\0') {
            char a = haystack[i + j];
            char b = needle[j];
            if (a >= 'A' && a <= 'Z') {
                a = (char)(a - 'A' + 'a');
            }
            if (b >= 'A' && b <= 'Z') {
                b = (char)(b - 'A' + 'a');
            }
            if (a != b) {
                break;
            }
            j++;
        }
        if (j == nlen) {
            return 1;
        }
    }
    return 0;
}

/* Negates a raw GError code for the negative-status convention.
 * A negative (or zero) code clamps to -1: negating it would yield a
 * positive 1..9 value colliding with the status sentinels (8 would
 * even trigger the Blood retry loop). */
static int32_t neg_code(int32_t code) {
    if (code <= 0) {
        return -1;
    }
    return -code;
}

/* GIOErrorEnum codes (gioerror.h / gioenums.h). */
#define GIO_ERROR_NOT_FOUND_CODE 1
#define GIO_ERROR_PERMISSION_DENIED_CODE 14
#define GIO_ERROR_CANCELLED_CODE 19
#define GIO_ERROR_TIMED_OUT_CODE 24
/* GDBusError codes (gdbuserror.h). */
#define GDBUS_ERROR_NO_REPLY_CODE 4
#define GDBUS_ERROR_SERVICE_UNKNOWN_CODE 2
#define GDBUS_ERROR_ACCESS_DENIED_CODE 9
#define GDBUS_ERROR_AUTH_FAILED_CODE 10
#define GDBUS_ERROR_TIMED_OUT_CODE 16

/* Maps a GError to a status code strictly by (quark, code) for the
 * Secret, GIO, and GDBus domains; message keywords are only a fallback
 * for locked/access/daemon classes. The error is NOT freed here; the
 * caller frees it after mapping (still only the numeric status
 * escapes, never the message). */
static int32_t map_gerror(const blood_gerror_t *err) {
    const char *message = "";
    uint32_t secret_quark;
    uint32_t gio_quark;
    uint32_t dbus_quark;

    if (err == NULL) {
        return -1;
    }
    if (err->message != NULL) {
        message = err->message;
    }
    secret_quark = p_secret_error_quark != NULL ? p_secret_error_quark() : 0;
    if (secret_quark != 0 && err->domain == secret_quark) {
        switch (err->code) {
        case SECRET_ERROR_IS_LOCKED_CODE:
            return ST_LOCKED;
        case SECRET_ERROR_NO_SUCH_OBJECT_CODE:
            return ST_NOT_FOUND;
        case SECRET_ERROR_NO_MATCHING_ATTRIBUTE_CODE:
            return ST_INVALID;
        default:
            return neg_code(err->code);
        }
    }
    gio_quark = p_g_io_error_quark != NULL ? p_g_io_error_quark() : 0;
    if (gio_quark != 0 && err->domain == gio_quark) {
        switch (err->code) {
        case GIO_ERROR_PERMISSION_DENIED_CODE:
            return ST_ACCESS_DENIED;
        case GIO_ERROR_CANCELLED_CODE:
        case GIO_ERROR_TIMED_OUT_CODE:
            /* Our own cancellable deadline (or the daemon's timeout):
             * the service did not answer in time. */
            return ST_NO_DAEMON;
        case GIO_ERROR_NOT_FOUND_CODE:
            return ST_NOT_FOUND;
        default:
            return neg_code(err->code);
        }
    }
    dbus_quark = p_g_dbus_error_quark != NULL ? p_g_dbus_error_quark() : 0;
    if (dbus_quark != 0 && err->domain == dbus_quark) {
        switch (err->code) {
        case GDBUS_ERROR_SERVICE_UNKNOWN_CODE:
        case GDBUS_ERROR_NO_REPLY_CODE:
        case GDBUS_ERROR_TIMED_OUT_CODE:
            return ST_NO_DAEMON;
        case GDBUS_ERROR_ACCESS_DENIED_CODE:
        case GDBUS_ERROR_AUTH_FAILED_CODE:
            return ST_ACCESS_DENIED;
        default:
            return neg_code(err->code);
        }
    }
    if (contains_ci(message, "IsLocked") ||
        contains_ci(message, "collection is locked")) {
        return ST_LOCKED;
    }
    if (contains_ci(message, "AccessDenied") ||
        contains_ci(message, "NotAuthorized") ||
        contains_ci(message, "Authentication")) {
        return ST_ACCESS_DENIED;
    }
    if (contains_ci(message, "ServiceUnknown") ||
        contains_ci(message, "org.freedesktop.secrets") ||
        contains_ci(message, "SecretServiceNotAvailable") ||
        contains_ci(message, "Cannot autolaunch") ||
        contains_ci(message, "no such file or directory")) {
        return ST_NO_DAEMON;
    }
    return neg_code(err->code);
}

static void free_error(blood_gerror_t *err) {
    if (err != NULL && p_g_error_free != NULL) {
        p_g_error_free(err);
    }
}

/* Frees a transfer-full GList of GObjects (collections, search
 * results): g_list_free_full when available, else an unref loop plus
 * g_list_free. Safe on NULL. */
static void free_object_list(blood_glist_t *list) {
    blood_glist_t *head;
    blood_glist_t *node;
    if (list == NULL) {
        return;
    }
    if (p_g_list_free_full != NULL && p_g_object_unref != NULL) {
        p_g_list_free_full(list, p_g_object_unref);
        return;
    }
    head = list;
    for (node = list; node != NULL; node = node->next) {
        if (node->data != NULL && p_g_object_unref != NULL) {
            p_g_object_unref(node->data);
        }
    }
    if (p_g_list_free != NULL) {
        p_g_list_free(head);
    }
}

/* ------------------------------------------------------------------ */
/* GCancellable deadline: the libsecret *_sync calls may block          */
/* indefinitely, so every blocking call runs under a GCancellable a     */
/* timer thread cancels after OPERATION_TIMEOUT_MS.                     */
/* ------------------------------------------------------------------ */
#define OPERATION_TIMEOUT_MS 5000

/* The timer sleeps on a condition variable signaled by
 * deadline_finish, so a normal ~1 ms D-Bus call wakes the thread
 * immediately instead of stalling up to one 10 ms poll interval on
 * pthread_join. The mutex also guards `finished`: the timed wait
 * uses CLOCK_REALTIME (the default), matching pthread_cond_timedwait
 * with a plain pthread_cond_init. */
typedef struct {
    void *cancellable;
    pthread_mutex_t mutex;
    pthread_cond_t cond;
    int finished; /* guarded by mutex */
} timeout_ctx_t;

typedef struct {
    timeout_ctx_t *ctx;
    pthread_t thread;
    int active;
} deadline_t;

static void *timeout_thread(void *arg) {
    timeout_ctx_t *ctx = (timeout_ctx_t *)arg;
    struct timespec deadline;
    int finished;
    if (clock_gettime(CLOCK_REALTIME, &deadline) != 0) {
        return NULL;
    }
    deadline.tv_sec += OPERATION_TIMEOUT_MS / 1000;
    deadline.tv_nsec += (OPERATION_TIMEOUT_MS % 1000) * 1000000L;
    if (deadline.tv_nsec >= 1000000000L) {
        deadline.tv_sec += 1;
        deadline.tv_nsec -= 1000000000L;
    }
    pthread_mutex_lock(&ctx->mutex);
    while (!ctx->finished) {
        int rc = pthread_cond_timedwait(&ctx->cond, &ctx->mutex, &deadline);
        /* ETIMEDOUT (deadline reached) and any other error both end
         * the wait; only a clean signal (0) loops to re-check
         * `finished`, so a failed wait cannot spin past the deadline. */
        if (rc != 0) {
            break;
        }
    }
    finished = ctx->finished;
    pthread_mutex_unlock(&ctx->mutex);
    if (!finished && p_cancellable_cancel != NULL &&
        ctx->cancellable != NULL) {
        p_cancellable_cancel(ctx->cancellable);
    }
    return NULL;
}

static void deadline_start(deadline_t *d) {
    d->ctx = NULL;
    d->active = 0;
    if (p_cancellable_new == NULL) {
        return;
    }
    d->ctx = (timeout_ctx_t *)malloc(sizeof(timeout_ctx_t));
    if (d->ctx == NULL) {
        return;
    }
    d->ctx->cancellable = p_cancellable_new();
    if (d->ctx->cancellable == NULL) {
        free(d->ctx);
        d->ctx = NULL;
        return;
    }
    if (pthread_mutex_init(&d->ctx->mutex, NULL) != 0) {
        if (p_g_object_unref != NULL) {
            p_g_object_unref(d->ctx->cancellable);
        }
        free(d->ctx);
        d->ctx = NULL;
        return;
    }
    if (pthread_cond_init(&d->ctx->cond, NULL) != 0) {
        pthread_mutex_destroy(&d->ctx->mutex);
        if (p_g_object_unref != NULL) {
            p_g_object_unref(d->ctx->cancellable);
        }
        free(d->ctx);
        d->ctx = NULL;
        return;
    }
    d->ctx->finished = 0;
    if (pthread_create(&d->thread, NULL, timeout_thread, d->ctx) != 0) {
        pthread_cond_destroy(&d->ctx->cond);
        pthread_mutex_destroy(&d->ctx->mutex);
        if (p_g_object_unref != NULL) {
            p_g_object_unref(d->ctx->cancellable);
        }
        free(d->ctx);
        d->ctx = NULL;
        return;
    }
    d->active = 1;
}

static void *deadline_cancellable(const deadline_t *d) {
    return d->ctx != NULL ? d->ctx->cancellable : NULL;
}

static void deadline_finish(deadline_t *d) {
    if (d->ctx == NULL) {
        return;
    }
    /* Signal the timer thread so pthread_join returns at once
     * instead of waiting out the old 10 ms poll interval. */
    pthread_mutex_lock(&d->ctx->mutex);
    d->ctx->finished = 1;
    pthread_cond_broadcast(&d->ctx->cond);
    pthread_mutex_unlock(&d->ctx->mutex);
    if (d->active) {
        pthread_join(d->thread, NULL);
    }
    pthread_cond_destroy(&d->ctx->cond);
    pthread_mutex_destroy(&d->ctx->mutex);
    if (p_g_object_unref != NULL) {
        p_g_object_unref(d->ctx->cancellable);
    }
    free(d->ctx);
    d->ctx = NULL;
    d->active = 0;
}

/* ------------------------------------------------------------------ */
/* Packed-input reader                                                 */
/* ------------------------------------------------------------------ */
typedef struct {
    const uint8_t *buf;
    size_t len;
    size_t pos;
    int bad;
} reader_t;

static uint32_t rd_u32(reader_t *r) {
    uint32_t v;
    if (r->bad || r->pos > r->len || r->len - r->pos < 4) {
        r->bad = 1;
        return 0;
    }
    v = (uint32_t)r->buf[r->pos] | ((uint32_t)r->buf[r->pos + 1] << 8) |
        ((uint32_t)r->buf[r->pos + 2] << 16) |
        ((uint32_t)r->buf[r->pos + 3] << 24);
    r->pos += 4;
    return v;
}

static int rd_field(reader_t *r, const uint8_t **ptr, size_t *out_len) {
    uint32_t n = rd_u32(r);
    if (r->bad || (size_t)n > r->len - r->pos) {
        r->bad = 1;
        return 0;
    }
    *ptr = r->buf + r->pos;
    *out_len = (size_t)n;
    r->pos += (size_t)n;
    return 1;
}

/* Field -> NUL-terminated heap string. NULL on bad input or an
 * embedded NUL (text fields must never smuggle one in). */
static char *rd_cstr(reader_t *r) {
    const uint8_t *ptr;
    size_t len;
    char *out;
    if (!rd_field(r, &ptr, &len)) {
        return NULL;
    }
    if (memchr(ptr, '\0', len) != NULL) {
        r->bad = 1;
        return NULL;
    }
    /* len is a u32 field length, but guard the len + 1 allocation
     * against size_t wraparound before malloc. */
    if (len == SIZE_MAX || len > SIZE_MAX - 1) {
        r->bad = 1;
        return NULL;
    }
    out = (char *)malloc(len + 1);
    if (out == NULL) {
        r->bad = 1;
        return NULL;
    }
    if (len > 0) {
        memcpy(out, ptr, len);
    }
    out[len] = '\0';
    return out;
}

typedef struct {
    char *name;
    char **names;
    size_t count;
} schema_in_t;

typedef struct {
    char **keys;
    char **values;
    size_t count;
} attrs_in_t;

static void free_schema_in(schema_in_t *s) {
    size_t i;
    if (s->names != NULL) {
        for (i = 0; i < s->count; i++) {
            free(s->names[i]);
        }
        free(s->names);
    }
    free(s->name);
    s->name = NULL;
    s->names = NULL;
    s->count = 0;
}

static void free_attrs_in(attrs_in_t *a) {
    size_t i;
    if (a->keys != NULL) {
        for (i = 0; i < a->count; i++) {
            free(a->keys[i]);
        }
        free(a->keys);
    }
    if (a->values != NULL) {
        for (i = 0; i < a->count; i++) {
            free(a->values[i]);
        }
        free(a->values);
    }
    a->keys = NULL;
    a->values = NULL;
    a->count = 0;
}

static int parse_schema(reader_t *r, schema_in_t *out) {
    uint32_t n;
    uint32_t i;
    out->name = NULL;
    out->names = NULL;
    out->count = 0;
    out->name = rd_cstr(r);
    if (out->name == NULL) {
        return 0;
    }
    n = rd_u32(r);
    if (r->bad || n > MAX_SCHEMA_NAMES) {
        r->bad = 1;
        return 0;
    }
    out->count = (size_t)n;
    if (n > 0) {
        out->names = (char **)calloc((size_t)n, sizeof(char *));
        if (out->names == NULL) {
            r->bad = 1;
            return 0;
        }
    }
    for (i = 0; i < n; i++) {
        out->names[i] = rd_cstr(r);
        if (out->names[i] == NULL) {
            return 0;
        }
    }
    return 1;
}

static int parse_attrs(reader_t *r, attrs_in_t *out) {
    uint32_t n;
    uint32_t i;
    out->keys = NULL;
    out->values = NULL;
    out->count = 0;
    n = rd_u32(r);
    if (r->bad || n > MAX_ATTRIBUTES) {
        r->bad = 1;
        return 0;
    }
    out->count = (size_t)n;
    if (n > 0) {
        out->keys = (char **)calloc((size_t)n, sizeof(char *));
        out->values = (char **)calloc((size_t)n, sizeof(char *));
        if (out->keys == NULL || out->values == NULL) {
            r->bad = 1;
            return 0;
        }
    }
    for (i = 0; i < n; i++) {
        out->keys[i] = rd_cstr(r);
        if (out->keys[i] == NULL) {
            return 0;
        }
        out->values[i] = rd_cstr(r);
        if (out->values[i] == NULL) {
            return 0;
        }
    }
    return 1;
}

/* Cross-checks the parsed schema + attributes, mirroring the Blood
 * validators: non-empty schema name, non-empty duplicate-free schema
 * attribute names, non-empty duplicate-free attribute keys, every key
 * declared by the schema, and (unless `allow_empty_attrs`, search) a
 * non-empty attribute list. Returns 1 when valid. */
static int validate_parsed(const schema_in_t *sin, const attrs_in_t *attrs,
                           int allow_empty_attrs) {
    size_t i;
    size_t j;
    if (sin->name == NULL || sin->name[0] == '\0') {
        return 0;
    }
    for (i = 0; i < sin->count; i++) {
        if (sin->names[i] == NULL || sin->names[i][0] == '\0') {
            return 0;
        }
        for (j = 0; j < i; j++) {
            if (strcmp(sin->names[j], sin->names[i]) == 0) {
                return 0;
            }
        }
    }
    if (attrs->count == 0 && !allow_empty_attrs) {
        return 0;
    }
    for (i = 0; i < attrs->count; i++) {
        int declared = 0;
        if (attrs->keys[i] == NULL || attrs->keys[i][0] == '\0') {
            return 0;
        }
        for (j = 0; j < i; j++) {
            if (strcmp(attrs->keys[j], attrs->keys[i]) == 0) {
                return 0;
            }
        }
        for (j = 0; j < sin->count; j++) {
            if (strcmp(sin->names[j], attrs->keys[i]) == 0) {
                declared = 1;
                break;
            }
        }
        if (!declared) {
            return 0;
        }
    }
    return 1;
}

static char *xstrdup(const char *s) {
    size_t len;
    char *out;
    if (s == NULL) {
        s = "";
    }
    len = strlen(s);
    out = (char *)malloc(len + 1);
    if (out == NULL) {
        return NULL;
    }
    memcpy(out, s, len + 1);
    return out;
}

/* Builds a libsecret schema from the parsed prelude. The attribute
 * table maps every declared name to SECRET_SCHEMA_ATTRIBUTE_STRING
 * (0, passed as a pointer-sized integer, per secret_schema_newv). */
static void *build_schema(const schema_in_t *sin) {
    void *table;
    void *schema;
    size_t i;
    /* xstrdup allocates with malloc, so the destroy function is free
     * (allocator-matched; g_free would be a mismatched pair). */
    table = p_hash_new_full(p_g_str_hash, p_g_str_equal, free, NULL);
    if (table == NULL) {
        return NULL;
    }
    for (i = 0; i < sin->count; i++) {
        char *key = xstrdup(sin->names[i]);
        if (key == NULL) {
            p_hash_unref(table);
            return NULL;
        }
        p_hash_insert(table, key, (void *)(intptr_t)0);
    }
    schema = p_schema_newv(sin->name, 0, table);
    p_hash_unref(table);
    return schema;
}

static void *build_attrs_hash(const attrs_in_t *attrs) {
    void *table;
    size_t i;
    table = p_hash_new_full(p_g_str_hash, p_g_str_equal, free, free);
    if (table == NULL) {
        return NULL;
    }
    for (i = 0; i < attrs->count; i++) {
        char *key = xstrdup(attrs->keys[i]);
        char *value = xstrdup(attrs->values[i]);
        if (key == NULL || value == NULL) {
            free(key);
            free(value);
            p_hash_unref(table);
            return NULL;
        }
        p_hash_insert(table, key, value);
    }
    return table;
}

/* ------------------------------------------------------------------ */
/* Packed-output writer (same layout conventions as win_cred)          */
/* ------------------------------------------------------------------ */
/* Mirrors the Blood-side MAX_PACKED_BYTES cap. */
#define MAX_PACKED_BYTES_C 16777216u

typedef struct {
    uint8_t *buf;
    size_t cap;
    size_t pos; /* logical bytes written; may exceed cap on overflow */
    int overflow;
    int bad; /* NULL source with a nonzero length */
} writer_t;

/* Advances the logical position by `len`, saturating instead of
 * wrapping. Returns 1 when the bytes fit the buffer (and the packed
 * cap), 0 when they do not (the caller then writes nothing). All
 * comparisons use subtraction form so no addition can overflow. */
static int wr_reserve(writer_t *w, size_t len) {
    if (w->pos > (size_t)MAX_PACKED_BYTES_C ||
        len > (size_t)MAX_PACKED_BYTES_C - w->pos || w->pos > w->cap ||
        len > w->cap - w->pos) {
        w->overflow = 1;
        if (len > SIZE_MAX - w->pos) {
            w->pos = SIZE_MAX;
        } else {
            w->pos += len;
        }
        return 0;
    }
    return 1;
}

static void wr_u32(writer_t *w, uint32_t value) {
    if (!wr_reserve(w, 4)) {
        return;
    }
    w->buf[w->pos] = (uint8_t)(value & 0xffu);
    w->buf[w->pos + 1] = (uint8_t)((value >> 8) & 0xffu);
    w->buf[w->pos + 2] = (uint8_t)((value >> 16) & 0xffu);
    w->buf[w->pos + 3] = (uint8_t)((value >> 24) & 0xffu);
    w->pos += 4;
}

static void wr_bytes(writer_t *w, const void *data, size_t len) {
    if (len > 0 && data == NULL) {
        w->bad = 1;
        (void)wr_reserve(w, len);
        return;
    }
    if (!wr_reserve(w, len)) {
        return;
    }
    if (len > 0) {
        memcpy(w->buf + w->pos, data, len);
    }
    w->pos += len;
}

static void wr_field_bytes(writer_t *w, const void *data, size_t len) {
    if (len > (size_t)UINT32_MAX) {
        /* The length prefix cannot represent this field: report the
         * required size as past every cap instead of truncating. */
        w->bad = 1;
        (void)wr_reserve(w, len);
        return;
    }
    wr_u32(w, (uint32_t)len);
    wr_bytes(w, data, len);
}

static void wr_field_cstr(writer_t *w, const char *text) {
    if (text == NULL) {
        wr_field_bytes(w, "", 0);
        return;
    }
    wr_field_bytes(w, text, strlen(text));
}

static int32_t finish_pack(writer_t *w) {
    uint32_t total;
    if (w->bad) {
        return -1;
    }
    total = w->pos > (size_t)UINT32_MAX ? UINT32_MAX : (uint32_t)w->pos;
    if (w->overflow) {
        if (w->cap >= 4 && w->buf != NULL) {
            w->buf[0] = (uint8_t)(total & 0xffu);
            w->buf[1] = (uint8_t)((total >> 8) & 0xffu);
            w->buf[2] = (uint8_t)((total >> 16) & 0xffu);
            w->buf[3] = (uint8_t)((total >> 24) & 0xffu);
        }
        return ST_BUFFER_TOO_SMALL;
    }
    if (w->cap >= 4 && w->buf != NULL) {
        w->buf[0] = (uint8_t)(total & 0xffu);
        w->buf[1] = (uint8_t)((total >> 8) & 0xffu);
        w->buf[2] = (uint8_t)((total >> 16) & 0xffu);
        w->buf[3] = (uint8_t)((total >> 24) & 0xffu);
    }
    return ST_OK;
}

static int32_t unavailable_status(void) {
    if (!ensure_loaded()) {
        return ST_NO_LIBRARY;
    }
    if (!dbus_env_present()) {
        return ST_NO_DAEMON;
    }
    return ST_OK;
}

/* Verifies (via the D-Bus service search, the same backend `search`
 * uses) that an item matching `table` carries xdg:schema == schema_name.
 * This fails closed on backends (e.g. libsecret's file backend) whose
 * password_*v* calls ignore the schema filter: lookup/clear must not
 * read or delete a foreign-schema item sharing the same attributes.
 * Returns 1 when a verified match exists, 0 when none does, and -1 on
 * error (with *status_out set to the mapped status). */
static int verify_matching_item(void *schema, void *table,
                                const char *schema_name, void *cancellable,
                                int32_t *status_out) {
    blood_gerror_t *err = NULL;
    void *service = NULL;
    blood_glist_t *items = NULL;
    blood_glist_t *node;
    int found = 0;

    service = p_service_get_sync(SECRET_SERVICE_LOAD_COLLECTIONS_FLAGS,
                                 cancellable, &err);
    if (service == NULL) {
        int32_t mapped = err != NULL ? map_gerror(err) : ST_NO_DAEMON;
        *status_out = (mapped == ST_LOCKED || mapped == ST_ACCESS_DENIED)
                          ? mapped
                          : ST_NO_DAEMON;
        free_error(err);
        return -1;
    }
    items = p_service_search_sync(service, schema, table,
                                  SECRET_SEARCH_ALL_FLAGS, cancellable,
                                  &err);
    if (err != NULL) {
        *status_out = map_gerror(err);
        free_object_list(items);
        p_g_object_unref(service);
        free_error(err);
        return -1;
    }
    for (node = items; node != NULL; node = node->next) {
        void *item = node->data;
        void *item_attrs = NULL;
        const char *item_schema = NULL;
        if (item == NULL) {
            continue;
        }
        if (p_item_attributes != NULL) {
            item_attrs = p_item_attributes(item);
        }
        if (item_attrs != NULL && p_hash_lookup != NULL) {
            item_schema =
                (const char *)p_hash_lookup(item_attrs, "xdg:schema");
            if (item_schema != NULL &&
                strcmp(item_schema, schema_name) == 0) {
                found = 1;
            }
            p_hash_unref(item_attrs);
        }
        if (found) {
            break;
        }
    }
    free_object_list(items);
    p_g_object_unref(service);
    free_error(err);
    return found ? 1 : 0;
}

/* ------------------------------------------------------------------ */
/* Entry points                                                        */
/* ------------------------------------------------------------------ */
int32_t blood_libsecret_available(void) {
    blood_gerror_t *err = NULL;
    void *service;
    deadline_t deadline;
    int32_t result = 0;
    if (unavailable_status() != ST_OK) {
        return 0;
    }
    deadline_start(&deadline);
    service = p_service_get_sync(SECRET_SERVICE_LOAD_COLLECTIONS_FLAGS,
                                 deadline_cancellable(&deadline), &err);
    if (service != NULL) {
        p_g_object_unref(service);
        result = 1;
    }
    deadline_finish(&deadline);
    free_error(err);
    return result;
}

int32_t blood_libsecret_store(const uint8_t *packed, size_t packed_len) {
    reader_t r;
    schema_in_t sin;
    attrs_in_t attrs;
    char *collection = NULL;
    char *label = NULL;
    const uint8_t *secret = NULL;
    size_t secret_len = 0;
    void *schema = NULL;
    void *table = NULL;
    void *value = NULL;
    blood_gerror_t *err = NULL;
    int32_t status = ST_OK;
    int ok;

    if (packed == NULL && packed_len > 0) {
        return ST_INVALID;
    }
    r.buf = packed;
    r.len = packed_len;
    r.pos = 0;
    r.bad = 0;
    sin.name = NULL;
    sin.names = NULL;
    sin.count = 0;
    attrs.keys = NULL;
    attrs.values = NULL;
    attrs.count = 0;

    if (!parse_schema(&r, &sin) || !(collection = rd_cstr(&r)) ||
        !(label = rd_cstr(&r)) || !parse_attrs(&r, &attrs) ||
        !rd_field(&r, &secret, &secret_len) || r.pos != r.len ||
        !validate_parsed(&sin, &attrs, 0)) {
        status = ST_INVALID;
        goto done;
    }
    status = unavailable_status();
    if (status != ST_OK) {
        goto done;
    }
    schema = build_schema(&sin);
    table = build_attrs_hash(&attrs);
    if (schema == NULL || table == NULL) {
        status = ST_INVALID;
        goto done;
    }
    if (secret_len > (size_t)PTRDIFF_MAX) {
        status = ST_INVALID;
        goto done;
    }
    /* secret_value_new copies the bytes; content type octet-stream
     * keeps arbitrary binary secrets (including NUL) intact. */
    value = p_value_new(secret_len > 0 ? (const char *)secret : "",
                        (ptrdiff_t)secret_len,
                        "application/octet-stream");
    if (value == NULL) {
        status = -1;
        goto done;
    }
    {
        deadline_t deadline;
        deadline_start(&deadline);
        ok = p_storev_binary(
            schema, table, collection[0] != '\0' ? collection : "default",
            label, value, deadline_cancellable(&deadline), &err);
        deadline_finish(&deadline);
    }
    if (!ok) {
        /* err == NULL with ok == 0 is the "no writable collection"
         * critical: a daemon-side refusal, not a caller error and
         * not a bare system-code failure. */
        status = err != NULL ? map_gerror(err) : ST_NO_DAEMON;
        goto done;
    }
    status = ST_OK;

done:
    if (value != NULL) {
        p_value_unref(value);
    }
    if (table != NULL) {
        p_hash_unref(table);
    }
    if (schema != NULL) {
        p_schema_unref(schema);
    }
    free_error(err);
    free(collection);
    free(label);
    free_schema_in(&sin);
    free_attrs_in(&attrs);
    return status;
}

int32_t blood_libsecret_lookup(const uint8_t *packed, size_t packed_len,
                               uint8_t *out, size_t out_cap) {
    reader_t r;
    schema_in_t sin;
    attrs_in_t attrs;
    void *schema = NULL;
    void *table = NULL;
    void *value = NULL;
    blood_gerror_t *err = NULL;
    int32_t status = ST_OK;
    writer_t w;

    if ((packed == NULL && packed_len > 0) || (out == NULL && out_cap > 0)) {
        return ST_INVALID;
    }
    r.buf = packed;
    r.len = packed_len;
    r.pos = 0;
    r.bad = 0;
    sin.name = NULL;
    sin.names = NULL;
    sin.count = 0;
    attrs.keys = NULL;
    attrs.values = NULL;
    attrs.count = 0;

    if (!parse_schema(&r, &sin) || !parse_attrs(&r, &attrs) ||
        r.pos != r.len || !validate_parsed(&sin, &attrs, 0)) {
        free_schema_in(&sin);
        free_attrs_in(&attrs);
        return ST_INVALID;
    }
    status = unavailable_status();
    if (status != ST_OK) {
        goto done;
    }
    schema = build_schema(&sin);
    table = build_attrs_hash(&attrs);
    if (schema == NULL || table == NULL) {
        status = ST_INVALID;
        goto done;
    }
    {
        deadline_t deadline;
        int32_t verify_status = ST_OK;
        int verified;
        deadline_start(&deadline);
        verified = verify_matching_item(
            schema, table, sin.name, deadline_cancellable(&deadline),
            &verify_status);
        if (verified < 0) {
            status = verify_status;
            deadline_finish(&deadline);
            goto done;
        }
        if (verified == 0) {
            status = ST_NOT_FOUND;
            deadline_finish(&deadline);
            goto done;
        }
        value = p_lookupv_binary(schema, table,
                                 deadline_cancellable(&deadline), &err);
        deadline_finish(&deadline);
    }
    if (value == NULL) {
        /* The binary lookup returns NULL with no error when nothing
         * matches: that is NotFound, not a system failure. */
        status = err != NULL ? map_gerror(err) : ST_NOT_FOUND;
        goto done;
    }
    {
        size_t len = 0;
        const char *data = p_value_get(value, &len);
        if ((data == NULL && len > 0) || len > (size_t)UINT32_MAX) {
            status = -1;
            goto done;
        }
        w.buf = out;
        w.cap = out_cap;
        w.pos = 0;
        w.overflow = 0;
        w.bad = 0;
        wr_u32(&w, 0); /* total_len placeholder */
        wr_u32(&w, (uint32_t)len);
        wr_bytes(&w, data, len);
        status = finish_pack(&w);
    }

done:
    if (value != NULL) {
        p_value_unref(value);
    }
    if (table != NULL) {
        p_hash_unref(table);
    }
    if (schema != NULL) {
        p_schema_unref(schema);
    }
    free_error(err);
    free_schema_in(&sin);
    free_attrs_in(&attrs);
    return status;
}

int32_t blood_libsecret_clear(const uint8_t *packed, size_t packed_len) {
    reader_t r;
    schema_in_t sin;
    attrs_in_t attrs;
    void *schema = NULL;
    void *table = NULL;
    blood_gerror_t *err = NULL;
    int32_t status = ST_OK;
    int ok;

    if (packed == NULL && packed_len > 0) {
        return ST_INVALID;
    }
    r.buf = packed;
    r.len = packed_len;
    r.pos = 0;
    r.bad = 0;
    sin.name = NULL;
    sin.names = NULL;
    sin.count = 0;
    attrs.keys = NULL;
    attrs.values = NULL;
    attrs.count = 0;

    if (!parse_schema(&r, &sin) || !parse_attrs(&r, &attrs) ||
        r.pos != r.len || !validate_parsed(&sin, &attrs, 0)) {
        free_schema_in(&sin);
        free_attrs_in(&attrs);
        return ST_INVALID;
    }
    status = unavailable_status();
    if (status != ST_OK) {
        goto done;
    }
    schema = build_schema(&sin);
    table = build_attrs_hash(&attrs);
    if (schema == NULL || table == NULL) {
        status = ST_INVALID;
        goto done;
    }
    {
        deadline_t deadline;
        int32_t verify_status = ST_OK;
        int verified;
        deadline_start(&deadline);
        verified = verify_matching_item(
            schema, table, sin.name, deadline_cancellable(&deadline),
            &verify_status);
        if (verified < 0) {
            status = verify_status;
            deadline_finish(&deadline);
            goto done;
        }
        if (verified == 0) {
            status = ST_NO_MATCH;
            deadline_finish(&deadline);
            goto done;
        }
        ok = p_clearv(schema, table, deadline_cancellable(&deadline),
                      &err);
        deadline_finish(&deadline);
    }
    if (err != NULL) {
        status = map_gerror(err);
        goto done;
    }
    status = ok ? ST_OK : ST_NO_MATCH;

done:
    if (table != NULL) {
        p_hash_unref(table);
    }
    if (schema != NULL) {
        p_schema_unref(schema);
    }
    free_error(err);
    free_schema_in(&sin);
    free_attrs_in(&attrs);
    return status;
}

typedef struct {
    char *path;
    char *label;
} coll_in_t;

static char *object_path_owned(void *obj) {
    char *path = NULL;
    if (obj == NULL || p_g_object_get == NULL) {
        return NULL;
    }
    p_g_object_get(obj, "g-object-path", &path, (const char *)NULL);
    return path; /* transfer full: freed with p_g_free */
}

/* Resolves an item's collection label: the item object path is
 * "<collection-path>/<item-id>", and the collections loaded on the
 * service carry matching paths + labels. Falls back to the parent
 * path, then to "default". Returned string is malloc'd. */
static char *resolve_collection(const coll_in_t *colls, size_t ncolls,
                                const char *item_path) {
    char *parent;
    size_t i;
    const char *slash;
    if (item_path == NULL || item_path[0] == '\0') {
        return xstrdup("default");
    }
    slash = strrchr(item_path, '/');
    if (slash == NULL || slash == item_path) {
        return xstrdup("default");
    }
    parent = (char *)malloc((size_t)(slash - item_path) + 1);
    if (parent == NULL) {
        return xstrdup("default");
    }
    memcpy(parent, item_path, (size_t)(slash - item_path));
    parent[slash - item_path] = '\0';
    for (i = 0; i < ncolls; i++) {
        if (colls[i].path != NULL && strcmp(colls[i].path, parent) == 0 &&
            colls[i].label != NULL && colls[i].label[0] != '\0') {
            char *label = xstrdup(colls[i].label);
            free(parent);
            return label;
        }
    }
    return parent;
}

int32_t blood_libsecret_search(const uint8_t *packed, size_t packed_len,
                               uint8_t *out, size_t out_cap) {
    reader_t r;
    schema_in_t sin;
    attrs_in_t attrs;
    void *schema = NULL;
    void *table = NULL;
    void *service = NULL;
    blood_glist_t *items = NULL;
    blood_glist_t *colls_list = NULL;
    blood_gerror_t *err = NULL;
    coll_in_t *colls = NULL;
    size_t ncolls = 0;
    size_t cap_colls = 0;
    int32_t status = ST_OK;
    writer_t w;
    blood_glist_t *node;

    if ((packed == NULL && packed_len > 0) || (out == NULL && out_cap > 0)) {
        return ST_INVALID;
    }
    r.buf = packed;
    r.len = packed_len;
    r.pos = 0;
    r.bad = 0;
    sin.name = NULL;
    sin.names = NULL;
    sin.count = 0;
    attrs.keys = NULL;
    attrs.values = NULL;
    attrs.count = 0;

    if (!parse_schema(&r, &sin) || !parse_attrs(&r, &attrs) ||
        r.pos != r.len || !validate_parsed(&sin, &attrs, 1)) {
        free_schema_in(&sin);
        free_attrs_in(&attrs);
        return ST_INVALID;
    }
    status = unavailable_status();
    if (status != ST_OK) {
        goto done;
    }
    schema = build_schema(&sin);
    table = build_attrs_hash(&attrs);
    if (schema == NULL || table == NULL) {
        status = ST_INVALID;
        goto done;
    }
    {
        deadline_t deadline;
        deadline_start(&deadline);
        service = p_service_get_sync(
            SECRET_SERVICE_LOAD_COLLECTIONS_FLAGS,
            deadline_cancellable(&deadline), &err);
        if (service == NULL) {
            int32_t mapped = err != NULL ? map_gerror(err) : ST_NO_DAEMON;
            /* A bare failure to obtain the service object is a daemon
             * problem, not a caller error. */
            status = (mapped == ST_LOCKED || mapped == ST_ACCESS_DENIED)
                         ? mapped
                         : ST_NO_DAEMON;
            deadline_finish(&deadline);
            goto done;
        }
        /* Snapshot collection paths/labels. The list is transfer-full:
         * colls_list is freed (with a ref on every collection) in done. */
        if (p_service_get_collections != NULL) {
            blood_glist_t *cn;
            colls_list = p_service_get_collections(service);
            for (cn = colls_list; cn != NULL; cn = cn->next) {
                char *path;
                char *label_alloc = NULL;
                if (cn->data == NULL) {
                    continue;
                }
                if (ncolls == cap_colls) {
                    size_t ncap = cap_colls == 0 ? 8 : cap_colls * 2;
                    coll_in_t *grown;
                    if (ncap < cap_colls ||
                        ncap > SIZE_MAX / sizeof(coll_in_t)) {
                        status = -1;
                        deadline_finish(&deadline);
                        goto done;
                    }
                    grown =
                        (coll_in_t *)realloc(colls, ncap * sizeof(coll_in_t));
                    if (grown == NULL) {
                        status = -1;
                        deadline_finish(&deadline);
                        goto done;
                    }
                    colls = grown;
                    cap_colls = ncap;
                }
                path = object_path_owned(cn->data);
                if (p_collection_label != NULL) {
                    label_alloc = p_collection_label(cn->data);
                }
                colls[ncolls].path = path;
                colls[ncolls].label = label_alloc;
                ncolls++;
            }
        }

        items = p_service_search_sync(service, schema, table,
                                      SECRET_SEARCH_ALL_FLAGS,
                                      deadline_cancellable(&deadline), &err);
        deadline_finish(&deadline);
    }
    if (items == NULL && err != NULL) {
        status = map_gerror(err);
        goto done;
    }

    w.buf = out;
    w.cap = out_cap;
    w.pos = 0;
    w.overflow = 0;
    w.bad = 0;
    wr_u32(&w, 0); /* total_len placeholder */
    wr_u32(&w, 0); /* count placeholder, patched after the loop */
    {
        uint32_t count = 0;
        for (node = items; node != NULL; node = node->next) {
            void *item = node->data;
            char *label_alloc = NULL;
            char *item_path = NULL;
            char *collection = NULL;
            void *item_attrs = NULL;
            blood_glist_t *keys = NULL;
            uint32_t acount = 0;
            blood_glist_t *kn;
            const char *item_schema = NULL;

            if (item == NULL) {
                continue;
            }
            if (p_item_attributes != NULL) {
                /* Transfer-full: unref'd after every iteration below. */
                item_attrs = p_item_attributes(item);
            }
            if (item_attrs != NULL && p_hash_lookup != NULL) {
                item_schema =
                    (const char *)p_hash_lookup(item_attrs, "xdg:schema");
            }
            if (item_schema == NULL || strcmp(item_schema, sin.name) != 0) {
                /* Foreign-schema (or schemaless) item: fail closed by
                 * never surfacing it, exactly as lookup/clear verify. */
                if (item_attrs != NULL && p_hash_unref != NULL) {
                    p_hash_unref(item_attrs);
                }
                continue;
            }
            if (p_item_label != NULL) {
                label_alloc = p_item_label(item);
            }
            if (item_attrs != NULL && p_hash_get_keys != NULL) {
                keys = p_hash_get_keys(item_attrs);
            }
            for (kn = keys; kn != NULL; kn = kn->next) {
                if (kn->data == NULL) {
                    continue;
                }
                /* xdg:schema is internal addressing metadata, verified
                 * above and not surfaced (Memory stores never carry it). */
                if (strcmp((const char *)kn->data, "xdg:schema") == 0) {
                    continue;
                }
                acount++;
            }
            item_path = object_path_owned(item);
            collection = resolve_collection(colls, ncolls, item_path);

            wr_field_cstr(&w, collection);
            wr_field_cstr(&w, label_alloc);
            wr_u32(&w, acount);
            for (kn = keys; kn != NULL; kn = kn->next) {
                const char *key = (const char *)kn->data;
                const char *value = NULL;
                if (key == NULL ||
                    strcmp(key, "xdg:schema") == 0) {
                    continue;
                }
                if (item_attrs != NULL && p_hash_lookup != NULL) {
                    value = (const char *)p_hash_lookup(item_attrs, key);
                }
                wr_field_cstr(&w, key);
                wr_field_cstr(&w, value);
            }
            count++;
            if (keys != NULL && p_g_list_free != NULL) {
                p_g_list_free(keys);
            }
            if (item_attrs != NULL && p_hash_unref != NULL) {
                p_hash_unref(item_attrs);
            }
            if (label_alloc != NULL && p_g_free != NULL) {
                p_g_free(label_alloc);
            }
            if (item_path != NULL && p_g_free != NULL) {
                p_g_free(item_path);
            }
            free(collection);
        }
        if (!w.overflow && w.cap >= 8 && w.buf != NULL) {
            w.buf[4] = (uint8_t)(count & 0xffu);
            w.buf[5] = (uint8_t)((count >> 8) & 0xffu);
            w.buf[6] = (uint8_t)((count >> 16) & 0xffu);
            w.buf[7] = (uint8_t)((count >> 24) & 0xffu);
        }
    }
    status = finish_pack(&w);

done:
    free_object_list(items);
    free_object_list(colls_list);
    if (service != NULL) {
        p_g_object_unref(service);
    }
    if (table != NULL) {
        p_hash_unref(table);
    }
    if (schema != NULL) {
        p_schema_unref(schema);
    }
    free_error(err);
    {
        size_t i;
        for (i = 0; i < ncolls; i++) {
            if (colls[i].path != NULL && p_g_free != NULL) {
                p_g_free(colls[i].path);
            }
            if (colls[i].label != NULL && p_g_free != NULL) {
                p_g_free(colls[i].label);
            }
        }
        free(colls);
    }
    free_schema_in(&sin);
    free_attrs_in(&attrs);
    return status;
}
