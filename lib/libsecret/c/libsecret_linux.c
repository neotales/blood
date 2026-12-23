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

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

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
typedef void *(*fn_value_new)(const char *, size_t, const char *);
typedef const char *(*fn_value_get)(void *, size_t *);
typedef void (*fn_value_unref)(void *);
typedef uint32_t (*fn_secret_error_quark)(void);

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

static int g_tried;
static int g_loaded;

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
static int ensure_loaded(void) {
    void *h_secret;
    void *h_glib;
    void *h_gobject;
    void *h_gio;

    if (g_tried) {
        return g_loaded;
    }
    g_tried = 1;

    h_secret = dlopen("libsecret-1.so.0", RTLD_LAZY | RTLD_GLOBAL);
    if (h_secret == NULL) {
        return 0;
    }
    h_glib = dlopen("libglib-2.0.so.0", RTLD_LAZY | RTLD_GLOBAL);
    h_gobject = dlopen("libgobject-2.0.so.0", RTLD_LAZY | RTLD_GLOBAL);
    h_gio = dlopen("libgio-2.0.so.0", RTLD_LAZY | RTLD_GLOBAL);
    (void)h_gio; /* GIO symbols are looked up via RTLD_DEFAULT below. */

#define RESOLVE(target, handle, name)                                     \
    do {                                                                  \
        target = (void *)sym_from(handle, name);                          \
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

#undef RESOLVE

    if (p_hash_new_full == NULL || p_hash_insert == NULL ||
        p_hash_unref == NULL || p_hash_get_keys == NULL ||
        p_hash_lookup == NULL || p_g_free == NULL ||
        p_g_object_unref == NULL || p_g_object_get == NULL ||
        p_g_list_free == NULL || p_g_error_free == NULL ||
        p_g_str_hash == NULL || p_g_str_equal == NULL ||
        p_schema_newv == NULL || p_schema_unref == NULL ||
        p_storev_binary == NULL || p_lookupv_binary == NULL ||
        p_clearv == NULL || p_service_get_sync == NULL ||
        p_service_search_sync == NULL || p_value_new == NULL ||
        p_value_get == NULL || p_value_unref == NULL) {
        return 0;
    }
    /* Optional (search-only) symbols may be absent on very old
     * libsecret builds; g_loaded still counts as usable and search
     * degrades to collection "default" / empty labels. */
    g_loaded = 1;
    return 1;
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

/* Maps a GError to a status code. The error is NOT freed here; the
 * caller frees it after mapping (still only the numeric status
 * escapes, never the message). */
static int32_t map_gerror(const blood_gerror_t *err) {
    const char *domain_name = "";
    const char *message = "";
    uint32_t secret_quark;

    if (err == NULL) {
        return -1;
    }
    if (p_g_quark_to_string != NULL) {
        const char *s = p_g_quark_to_string(err->domain);
        if (s != NULL) {
            domain_name = s;
        }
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
            return err->code != 0 ? -err->code : -1;
        }
    }
    if (contains_ci(domain_name, "IsLocked") ||
        contains_ci(message, "IsLocked") ||
        contains_ci(message, "collection is locked")) {
        return ST_LOCKED;
    }
    if (contains_ci(domain_name, "AccessDenied") ||
        contains_ci(domain_name, "NotAuthorized") ||
        contains_ci(message, "AccessDenied") ||
        contains_ci(message, "NotAuthorized") ||
        contains_ci(message, "Authentication")) {
        return ST_ACCESS_DENIED;
    }
    if (contains_ci(domain_name, "ServiceUnknown") ||
        contains_ci(domain_name, "DBus") ||
        contains_ci(domain_name, "GDBusError") ||
        contains_ci(message, "org.freedesktop.secrets") ||
        contains_ci(message, "SecretServiceNotAvailable") ||
        contains_ci(message, "Cannot autolaunch") ||
        contains_ci(message, "no such file or directory")) {
        return ST_NO_DAEMON;
    }
    return err->code != 0 ? -err->code : -1;
}

static void free_error(blood_gerror_t *err) {
    if (err != NULL && p_g_error_free != NULL) {
        p_g_error_free(err);
    }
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
    if (r->bad || r->pos + 4 > r->len) {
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
    table = p_hash_new_full(p_g_str_hash, p_g_str_equal,
                            (blood_destroy_fn)p_g_free, NULL);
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
    table = p_hash_new_full(p_g_str_hash, p_g_str_equal,
                            (blood_destroy_fn)p_g_free,
                            (blood_destroy_fn)p_g_free);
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
typedef struct {
    uint8_t *buf;
    size_t cap;
    size_t pos;
    int overflow;
} writer_t;

static void wr_u32(writer_t *w, uint32_t value) {
    if (w->pos + 4 > w->cap) {
        w->overflow = 1;
        w->pos += 4;
        return;
    }
    w->buf[w->pos] = (uint8_t)(value & 0xffu);
    w->buf[w->pos + 1] = (uint8_t)((value >> 8) & 0xffu);
    w->buf[w->pos + 2] = (uint8_t)((value >> 16) & 0xffu);
    w->buf[w->pos + 3] = (uint8_t)((value >> 24) & 0xffu);
    w->pos += 4;
}

static void wr_bytes(writer_t *w, const void *data, size_t len) {
    if (w->pos + len > w->cap) {
        w->overflow = 1;
        w->pos += len;
        return;
    }
    if (len > 0 && data != NULL) {
        memcpy(w->buf + w->pos, data, len);
    }
    w->pos += len;
}

static void wr_field_bytes(writer_t *w, const void *data, size_t len) {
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
    uint32_t total = (uint32_t)w->pos;
    if (w->overflow) {
        if (w->cap >= 4) {
            w->buf[0] = (uint8_t)(total & 0xffu);
            w->buf[1] = (uint8_t)((total >> 8) & 0xffu);
            w->buf[2] = (uint8_t)((total >> 16) & 0xffu);
            w->buf[3] = (uint8_t)((total >> 24) & 0xffu);
        }
        return ST_BUFFER_TOO_SMALL;
    }
    if (w->cap >= 4) {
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

/* ------------------------------------------------------------------ */
/* Entry points                                                        */
/* ------------------------------------------------------------------ */
int32_t blood_libsecret_available(void) {
    blood_gerror_t *err = NULL;
    void *service;
    if (unavailable_status() != ST_OK) {
        return 0;
    }
    service = p_service_get_sync(SECRET_SERVICE_LOAD_COLLECTIONS_FLAGS,
                                 NULL, &err);
    if (service != NULL) {
        p_g_object_unref(service);
        free_error(err);
        return 1;
    }
    free_error(err);
    return 0;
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
        !rd_field(&r, &secret, &secret_len)) {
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
    /* secret_value_new copies the bytes; content type octet-stream
     * keeps arbitrary binary secrets (including NUL) intact. */
    value = p_value_new(secret_len > 0 ? (const char *)secret : "",
                        secret_len, "application/octet-stream");
    if (value == NULL) {
        status = -1;
        goto done;
    }
    ok = p_storev_binary(
        schema, table, collection[0] != '\0' ? collection : "default",
        label, value, NULL, &err);
    if (!ok) {
        status = err != NULL ? map_gerror(err) : -1;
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

    if (!parse_schema(&r, &sin) || !parse_attrs(&r, &attrs)) {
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
    value = p_lookupv_binary(schema, table, NULL, &err);
    if (value == NULL) {
        /* The binary lookup returns NULL with no error when nothing
         * matches: that is NotFound, not a system failure. */
        status = err != NULL ? map_gerror(err) : ST_NOT_FOUND;
        goto done;
    }
    {
        size_t len = 0;
        const char *data = p_value_get(value, &len);
        w.buf = out;
        w.cap = out_cap;
        w.pos = 0;
        w.overflow = 0;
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

    if (!parse_schema(&r, &sin) || !parse_attrs(&r, &attrs)) {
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
    ok = p_clearv(schema, table, NULL, &err);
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
    p_g_object_get(obj, "g-object-path", &path, NULL);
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

    if (!parse_schema(&r, &sin) || !parse_attrs(&r, &attrs)) {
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
    service = p_service_get_sync(SECRET_SERVICE_LOAD_COLLECTIONS_FLAGS,
                                 NULL, &err);
    if (service == NULL) {
        int32_t mapped = err != NULL ? map_gerror(err) : ST_NO_DAEMON;
        /* A bare failure to obtain the service object is a daemon
         * problem, not a caller error. */
        status = (mapped == ST_LOCKED || mapped == ST_ACCESS_DENIED)
                     ? mapped
                     : ST_NO_DAEMON;
        goto done;
    }
    /* Snapshot collection paths/labels (borrowed list: never freed). */
    if (p_service_get_collections != NULL) {
        blood_glist_t *cn;
        for (cn = p_service_get_collections(service); cn != NULL;
             cn = cn->next) {
            char *path;
            char *label_alloc = NULL;
            if (ncolls == cap_colls) {
                size_t ncap = cap_colls == 0 ? 8 : cap_colls * 2;
                coll_in_t *grown =
                    (coll_in_t *)realloc(colls, ncap * sizeof(coll_in_t));
                if (grown == NULL) {
                    break;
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
                                  SECRET_SEARCH_ALL_FLAGS, NULL, &err);
    if (items == NULL && err != NULL) {
        status = map_gerror(err);
        goto done;
    }

    w.buf = out;
    w.cap = out_cap;
    w.pos = 0;
    w.overflow = 0;
    wr_u32(&w, 0); /* total_len placeholder */
    {
        uint32_t count = 0;
        blood_glist_t *scan;
        for (scan = items; scan != NULL; scan = scan->next) {
            count++;
        }
        wr_u32(&w, count);
    }
    for (node = items; node != NULL; node = node->next) {
        void *item = node->data;
        char *label_alloc = NULL;
        char *item_path = NULL;
        char *collection = NULL;
        void *item_attrs = NULL;
        blood_glist_t *keys = NULL;
        uint32_t acount = 0;
        blood_glist_t *kn;

        if (item == NULL) {
            continue;
        }
        if (p_item_label != NULL) {
            label_alloc = p_item_label(item);
        }
        if (p_item_attributes != NULL) {
            item_attrs = p_item_attributes(item);
        }
        if (item_attrs != NULL && p_hash_get_keys != NULL) {
            keys = p_hash_get_keys(item_attrs);
        }
        for (kn = keys; kn != NULL; kn = kn->next) {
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
            if (item_attrs != NULL && p_hash_lookup != NULL && key != NULL) {
                value = (const char *)p_hash_lookup(item_attrs, key);
            }
            wr_field_cstr(&w, key);
            wr_field_cstr(&w, value);
        }
        if (keys != NULL && p_g_list_free != NULL) {
            p_g_list_free(keys);
        }
        if (label_alloc != NULL && p_g_free != NULL) {
            p_g_free(label_alloc);
        }
        if (item_path != NULL && p_g_free != NULL) {
            p_g_free(item_path);
        }
        free(collection);
    }
    status = finish_pack(&w);

done:
    if (items != NULL && p_g_list_free_full != NULL &&
        p_g_object_unref != NULL) {
        p_g_list_free_full(items, (blood_destroy_fn)p_g_object_unref);
    }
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
