/* osx_keychain: macOS Keychain (Security.framework) backend.
 *
 * Blood passes UTF-8 byte slices; this shim builds SecItem query
 * dictionaries (kSecClassGenericPassword / kSecClassInternetPassword) and
 * packs results back into a caller-owned byte buffer:
 *
 *   get:   u32 total_len | u32 item_class |
 *          field(service) field(account) field(label) field(access_group)
 *          field(secret)
 *   list:  u32 total_len | u32 count |
 *          per entry: field(service) field(account) field(label)
 *                     field(access_group)
 *
 * where field(x) is `u32 len | len raw bytes` (UTF-8 text, or the raw
 * secret blob for the secret). All integers are little-endian. List
 * results come from an attributes-only query (kSecReturnAttributes, never
 * kSecReturnData), so listing never touches secret bytes. For internet
 * items the `service` field carries the server (`kSecAttrServer`).
 *
 * If the output buffer is too small the shim returns status 7 and stores
 * the required total length in the first four bytes, so Blood can retry
 * with a right-sized buffer.
 *
 * Status codes: 0 ok, 1 unsupported, 2 not found, 3 duplicate item,
 * 4 auth failed, 5 interaction not allowed, 6 invalid input,
 * 7 buffer too small, 8 protocol/decode failure, otherwise negative =
 * raw OSStatus for KeychainError.SystemError (an unexpected positive
 * OSStatus is negated so it can never collide with sentinels 1..8).
 *
 * No secret byte is ever copied into a diagnostic; error paths return
 * only the numeric status. The secret handed to SecItemAdd/SecItemUpdate
 * lives in a malloc buffer owned through a custom CFAllocator whose
 * deallocate callback volatile-zeroes it before freeing, so no plaintext
 * copy lingers in freed heap even if the framework retains the CFDataRef
 * past the call. (The kSecValueData CFDataRef returned by
 * SecItemCopyMatching is allocated by Security.framework itself and must
 * not be mutated to wipe it; it is only read and released.)
 *
 * Every query sets kSecUseDataProtectionKeychain=true: access groups are
 * active only in the Data Protection keychain, and setting it uniformly
 * keeps add/get/update/delete/list addressing the same keychain. Items
 * written to the legacy file-based keychain by other tools or older
 * builds are therefore not visible to this shim.
 *
 * This shim does not suppress Security.framework UI (it never sets an
 * LAContext with interactionNotAllowed): in an interactive session a
 * locked keychain or ACL-gated item may prompt; headless sessions get
 * errSecInteractionNotAllowed/errSecAuthFailed instead.
 */
#include <Security/Security.h>
#include <CoreFoundation/CoreFoundation.h>

#include <limits.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define ST_OK 0
#define ST_UNSUPPORTED 1
#define ST_NOT_FOUND 2
#define ST_DUPLICATE 3
#define ST_AUTH_FAILED 4
#define ST_INTERACTION_NOT_ALLOWED 5
#define ST_INVALID 6
#define ST_BUFFER_TOO_SMALL 7
#define ST_PROTOCOL 8

/* Item class codes, shared with the Blood ItemClass enum. */
#define CLASS_GENERIC 1
#define CLASS_INTERNET 2

static int32_t map_status(OSStatus status) {
    switch (status) {
    case errSecSuccess:
        return ST_OK;
    case errSecItemNotFound:
        return ST_NOT_FOUND;
    case errSecDuplicateItem:
        return ST_DUPLICATE;
    case errSecAuthFailed:
        return ST_AUTH_FAILED;
    case errSecInteractionNotAllowed:
        return ST_INTERACTION_NOT_ALLOWED;
    case errSecParam:
        return ST_INVALID;
    case errSecUnimplemented:
        return ST_UNSUPPORTED;
    case errSecUserCanceled:
        return ST_AUTH_FAILED;
    default:
        /* Never hand back a raw positive OSStatus: values 1..8 would
         * masquerade as this shim's sentinel statuses (7 would even
         * trigger Blood's buffer-retry loop on garbage). Negating folds
         * them into the negative raw-OSStatus space instead. */
        return status > 0 ? -(int32_t)status : (int32_t)status;
    }
}

/* Allocation-failure status, kept distinct from ST_INVALID so callers
 * can tell "out of memory" (errSecAllocate) from malformed input. */
static int32_t oom_status(void) { return (int32_t)errSecAllocate; }

/* Volatile-zero wipe that the optimizer cannot elide (unlike plain
 * memset before free, and portable unlike Annex K memset_s). */
static void secure_zero(void *ptr, size_t len) {
    volatile unsigned char *p = (volatile unsigned char *)ptr;
    size_t i;
    if (ptr == NULL) {
        return;
    }
    for (i = 0; i < len; i++) {
        p[i] = 0;
    }
}

static int has_nul(const uint8_t *bytes, size_t len) {
    size_t i;
    for (i = 0; i < len; i++) {
        if (bytes[i] == 0) {
            return 1;
        }
    }
    return 0;
}

/* --- output packing ---------------------------------------------------- */

typedef struct {
    uint8_t *buf;
    size_t cap;
    size_t pos;
    int overflow; /* output buffer too small; pos still tracks the need */
    int failed;   /* encoding/allocation/protocol failure: abort packing */
} writer_t;

/* Saturating pos advance: pos accounting must never wrap size_t. */
static void wr_advance(writer_t *w, size_t len) {
    if (len > SIZE_MAX - w->pos) {
        w->pos = SIZE_MAX;
    } else {
        w->pos += len;
    }
}

static void wr_u32(writer_t *w, uint32_t value) {
    if (w->pos > w->cap || w->cap - w->pos < 4) {
        w->overflow = 1;
        wr_advance(w, 4);
        return;
    }
    w->buf[w->pos] = (uint8_t)(value & 0xffu);
    w->buf[w->pos + 1] = (uint8_t)((value >> 8) & 0xffu);
    w->buf[w->pos + 2] = (uint8_t)((value >> 16) & 0xffu);
    w->buf[w->pos + 3] = (uint8_t)((value >> 24) & 0xffu);
    wr_advance(w, 4);
}

static void wr_bytes(writer_t *w, const void *data, size_t len) {
    if (len > 0 && data == NULL) {
        w->failed = 1;
        return;
    }
    if (w->pos > w->cap || len > w->cap - w->pos) {
        w->overflow = 1;
        wr_advance(w, len);
        return;
    }
    if (len > 0) {
        memcpy(w->buf + w->pos, data, len);
    }
    wr_advance(w, len);
}

static void wr_field_bytes(writer_t *w, const void *data, size_t len) {
    if (len > (size_t)UINT32_MAX) {
        /* The packed format length-prefixes with u32; truncating would
         * corrupt the stream, so fail the pack instead. */
        w->failed = 1;
        return;
    }
    wr_u32(w, (uint32_t)len);
    wr_bytes(w, data, len);
}

/* CFString -> UTF-8 bytes appended as a length-prefixed field. A missing
 * or non-string value packs as an empty field. */
static void wr_field_cfstring(writer_t *w, const void *value) {
    CFStringRef text;
    CFIndex len;
    CFIndex max_bytes;
    CFIndex used = 0;
    char *tmp;

    if (value == NULL) {
        wr_field_bytes(w, "", 0);
        return;
    }
    text = (CFStringRef)value;
    if (CFGetTypeID(text) != CFStringGetTypeID()) {
        wr_field_bytes(w, "", 0);
        return;
    }
    len = CFStringGetLength(text);
    if (len == 0) {
        wr_field_bytes(w, "", 0);
        return;
    }
    max_bytes = CFStringGetMaximumSizeForEncoding(len, kCFStringEncodingUTF8);
    /* kCFNotFound (-1) or a size that would overflow the +1 below must
     * fail the pack, never wrap to malloc(0) or emit a silent "". */
    if (max_bytes < 0 || (size_t)max_bytes >= SIZE_MAX) {
        w->failed = 1;
        return;
    }
    tmp = (char *)malloc((size_t)max_bytes + 1);
    if (tmp == NULL) {
        w->failed = 1;
        return;
    }
    if (!CFStringGetBytes(text, CFRangeMake(0, len), kCFStringEncodingUTF8, 0,
                          false, (uint8_t *)tmp, max_bytes, &used)) {
        secure_zero(tmp, (size_t)max_bytes + 1);
        free(tmp);
        w->failed = 1;
        return;
    }
    wr_field_bytes(w, tmp, (size_t)used);
    secure_zero(tmp, (size_t)max_bytes + 1);
    free(tmp);
}

static void wr_field_from_dict(writer_t *w, CFDictionaryRef dict,
                               const void *key) {
    const void *value = CFDictionaryGetValue(dict, key);
    wr_field_cfstring(w, value);
}

static int32_t finish_pack(writer_t *w) {
    uint32_t packed_len;
    if (w->failed) {
        return ST_PROTOCOL;
    }
    /* The packed lengths are u32: a need/total that does not fit, or a
     * buffer too small to even report it (< 4 bytes), is a protocol
     * failure rather than a truncated length Blood would retry on. */
    if (w->pos > (size_t)UINT32_MAX || w->cap < 4) {
        return ST_PROTOCOL;
    }
    packed_len = (uint32_t)w->pos;
    w->buf[0] = (uint8_t)(packed_len & 0xffu);
    w->buf[1] = (uint8_t)((packed_len >> 8) & 0xffu);
    w->buf[2] = (uint8_t)((packed_len >> 16) & 0xffu);
    w->buf[3] = (uint8_t)((packed_len >> 24) & 0xffu);
    return w->overflow ? ST_BUFFER_TOO_SMALL : ST_OK;
}

/* --- SecItem query construction ---------------------------------------- */

static CFStringRef class_ref(int32_t item_class) {
    if (item_class == CLASS_GENERIC) {
        return kSecClassGenericPassword;
    }
    if (item_class == CLASS_INTERNET) {
        return kSecClassInternetPassword;
    }
    return NULL;
}

/* The attribute that carries the service (generic) or server (internet)
 * identity of an item. */
static CFStringRef service_key(int32_t item_class) {
    return class_ref(item_class) == kSecClassInternetPassword
               ? kSecAttrServer
               : kSecAttrService;
}

static CFStringRef make_cfstring(const uint8_t *bytes, size_t len) {
    /* Always Create-rule (even for an empty field) so callers can
     * CFRelease unconditionally; never hand back a CFSTR constant.
     * Returns NULL on invalid length/pointer or invalid UTF-8, and on
     * allocation failure; Blood-side callers pass valid UTF-8, so a NULL
     * there is reported as errSecAllocate (see oom_status). */
    if (len > (size_t)LONG_MAX || (len > 0 && bytes == NULL)) {
        return NULL;
    }
    return CFStringCreateWithBytes(kCFAllocatorDefault,
                                   len > 0 ? bytes : (const uint8_t *)"",
                                   (CFIndex)len, kCFStringEncodingUTF8,
                                   false);
}

/* --- wiping allocator for the secret CFData ---------------------------
 * The secret buffer carries its byte length in a header word just
 * before the pointer handed to CFDataCreateWithBytesNoCopy, so the
 * deallocate callback knows how many bytes to volatile-zero before
 * freeing. That makes the wipe robust even if Security.framework
 * retains the CFDataRef past SecItemAdd/SecItemUpdate: whenever the
 * framework finally drops it, the plaintext is scrubbed first.
 * Header size is rounded up to keep the payload maximally aligned. */
#define SECRET_HDR_SIZE \
    ((sizeof(size_t) + sizeof(max_align_t) - 1) / sizeof(max_align_t) * \
     sizeof(max_align_t))

static void *secret_allocate(CFIndex size, CFOptionFlags hint, void *info) {
    uint8_t *raw;
    (void)hint;
    (void)info;
    if (size < 0 || (size_t)size > SIZE_MAX - SECRET_HDR_SIZE) {
        return NULL;
    }
    raw = (uint8_t *)malloc(SECRET_HDR_SIZE + (size_t)size);
    if (raw == NULL) {
        return NULL;
    }
    memcpy(raw, &(size_t){(size_t)size}, sizeof(size_t));
    return raw + SECRET_HDR_SIZE;
}

static void secret_deallocate(void *ptr, void *info) {
    uint8_t *raw;
    size_t size = 0;
    (void)info;
    if (ptr == NULL) {
        return;
    }
    raw = (uint8_t *)ptr - SECRET_HDR_SIZE;
    memcpy(&size, raw, sizeof(size_t));
    secure_zero(raw, SECRET_HDR_SIZE + size);
    free(raw);
}

static void *secret_reallocate(void *ptr, const void *hint, CFIndex newsize,
                               CFOptionFlags flags, void *info) {
    uint8_t *raw;
    uint8_t *new_raw;
    size_t old_size = 0;
    size_t copy_len;
    (void)hint;
    (void)flags;
    (void)info;
    if (newsize < 0 || (size_t)newsize > SIZE_MAX - SECRET_HDR_SIZE) {
        return NULL;
    }
    new_raw = (uint8_t *)malloc(SECRET_HDR_SIZE + (size_t)newsize);
    if (new_raw == NULL) {
        return NULL;
    }
    memcpy(new_raw, &(size_t){(size_t)newsize}, sizeof(size_t));
    if (ptr != NULL) {
        raw = (uint8_t *)ptr - SECRET_HDR_SIZE;
        memcpy(&old_size, raw, sizeof(size_t));
        copy_len = old_size < (size_t)newsize ? old_size : (size_t)newsize;
        memcpy(new_raw + SECRET_HDR_SIZE, ptr, copy_len);
        secure_zero(raw, SECRET_HDR_SIZE + old_size);
        free(raw);
    }
    return new_raw + SECRET_HDR_SIZE;
}

static CFAllocatorRef make_secret_allocator(CFAllocatorRef *out_ref,
                                            CFAllocatorContext *out_ctx) {
    CFAllocatorContext *ctx = out_ctx;
    ctx->version = 0;
    ctx->info = NULL;
    ctx->retain = NULL;
    ctx->release = NULL;
    ctx->copyDescription = NULL;
    ctx->allocate = secret_allocate;
    ctx->reallocate = secret_reallocate;
    ctx->deallocate = secret_deallocate;
    ctx->preferredSizeIndex = NULL;
    *out_ref = CFAllocatorCreate(kCFAllocatorDefault, ctx);
    return *out_ref;
}

/* Builds a CFDataRef over a freshly malloc'd secret copy.
 * Create-rule: caller CFReleases, which wipes + frees via the custom
 * allocator. Returns NULL on any allocation/length failure (the copy
 * is already wiped and freed in that case). */
static CFDataRef make_secret_data(const uint8_t *secret, size_t secret_len) {
    CFAllocatorContext ctx;
    CFAllocatorRef allocator = NULL;
    CFDataRef data;
    uint8_t *copy = NULL;

    if (secret_len > (size_t)LONG_MAX ||
        (secret_len > 0 && secret == NULL)) {
        return NULL;
    }
    if (make_secret_allocator(&allocator, &ctx) == NULL) {
        return NULL;
    }
    /* Always allocate (even for an empty secret) so the pointer handed
     * to CFData is always one secret_deallocate can own. */
    copy = (uint8_t *)secret_allocate((CFIndex)secret_len, 0, NULL);
    if (copy == NULL) {
        CFRelease(allocator);
        return NULL;
    }
    if (secret_len > 0) {
        memcpy(copy, secret, secret_len);
    }
    data = CFDataCreateWithBytesNoCopy(allocator, copy,
                                       (CFIndex)secret_len, allocator);
    CFRelease(allocator);
    if (data == NULL) {
        secret_deallocate(copy, NULL);
        return NULL;
    }
    return data;
}

/* Mutable query dictionary with class and, when non-NULL, the service /
 * server and account constraints. Returns NULL on allocation failure.
 * Caller releases the dictionary. The key strings are borrowed (constants
 * or caller-owned), the value strings are retained by the dictionary. */
static CFMutableDictionaryRef base_query(int32_t item_class,
                                         CFStringRef service,
                                         CFStringRef account) {
    CFMutableDictionaryRef query =
        CFDictionaryCreateMutable(kCFAllocatorDefault, 0,
                                  &kCFTypeDictionaryKeyCallBacks,
                                  &kCFTypeDictionaryValueCallBacks);
    if (query == NULL) {
        return NULL;
    }
    CFDictionarySetValue(query, kSecClass, class_ref(item_class));
    /* Always the Data Protection keychain (see file header): without
     * this, kSecAttrAccessGroup is inactive on macOS, and mixing
     * keychains between add/get/delete would lose items. */
    CFDictionarySetValue(query, kSecUseDataProtectionKeychain,
                         kCFBooleanTrue);
    if (service != NULL) {
        CFDictionarySetValue(query, service_key(item_class), service);
    }
    if (account != NULL) {
        CFDictionarySetValue(query, kSecAttrAccount, account);
    }
    return query;
}

/* --- entry points ------------------------------------------------------ */

int32_t blood_osx_keychain_available(void) {
    /* Attribute-only probe for an item that cannot exist: errSecSuccess
     * (a planted probe item) or errSecItemNotFound both prove the
     * Security.framework keychain query works, without touching secret
     * data. Any other status (locked keychain, auth failure) reports
     * unavailable. This probe does not suppress framework UI (see file
     * header); it merely never asks for this item's secret, so there is
     * normally no item ACL to prompt for. */
    CFStringRef service = CFSTR("blood-osx-keychain.__probe__");
    CFStringRef account = CFSTR("__probe__");
    CFMutableDictionaryRef query = base_query(CLASS_GENERIC, service, account);
    CFTypeRef result = NULL;
    OSStatus status;
    int32_t available;

    if (query == NULL) {
        return 0;
    }
    CFDictionarySetValue(query, kSecMatchLimit, kSecMatchLimitOne);
    CFDictionarySetValue(query, kSecReturnAttributes, kCFBooleanTrue);
    status = SecItemCopyMatching(query, &result);
    available = (status == errSecSuccess || status == errSecItemNotFound)
                    ? 1
                    : 0;
    if (result != NULL) {
        CFRelease(result);
    }
    CFRelease(query);
    return available;
}

int32_t blood_osx_keychain_get(int32_t item_class, const uint8_t *service,
                               size_t service_len, const uint8_t *account,
                               size_t account_len, uint8_t *out,
                               size_t out_cap) {
    CFStringRef cf_service;
    CFStringRef cf_account;
    CFMutableDictionaryRef query;
    CFTypeRef result = NULL;
    OSStatus status;
    writer_t w;
    int32_t packed;

    if (class_ref(item_class) == NULL || service == NULL || service_len == 0 ||
        account == NULL || account_len == 0 ||
        (out_cap > 0 && out == NULL) ||
        has_nul(service, service_len) || has_nul(account, account_len)) {
        return ST_INVALID;
    }
    cf_service = make_cfstring(service, service_len);
    cf_account = make_cfstring(account, account_len);
    if (cf_service == NULL || cf_account == NULL) {
        if (cf_service != NULL) {
            CFRelease(cf_service);
        }
        if (cf_account != NULL) {
            CFRelease(cf_account);
        }
        return oom_status();
    }
    query = base_query(item_class, cf_service, cf_account);
    CFRelease(cf_service);
    CFRelease(cf_account);
    if (query == NULL) {
        return oom_status();
    }
    CFDictionarySetValue(query, kSecMatchLimit, kSecMatchLimitOne);
    CFDictionarySetValue(query, kSecReturnData, kCFBooleanTrue);
    CFDictionarySetValue(query, kSecReturnAttributes, kCFBooleanTrue);

    status = SecItemCopyMatching(query, &result);
    CFRelease(query);
    if (status != errSecSuccess) {
        /* Release a result the framework may have populated despite the
         * failure status; never leak it. */
        if (result != NULL) {
            CFRelease(result);
        }
        return map_status(status);
    }
    if (result == NULL || CFGetTypeID(result) != CFDictionaryGetTypeID()) {
        /* A success with no dictionary is a framework anomaly, not a
         * valid empty item: fail instead of masking it. */
        if (result != NULL) {
            CFRelease(result);
        }
        return ST_PROTOCOL;
    }

    w.buf = out;
    w.cap = out_cap;
    w.pos = 0;
    w.overflow = 0;
    w.failed = 0;
    wr_u32(&w, 0); /* total_len placeholder */
    wr_u32(&w, (uint32_t)item_class);
    {
        CFDictionaryRef dict = (CFDictionaryRef)result;
        const void *secret = CFDictionaryGetValue(dict, kSecValueData);
        wr_field_from_dict(&w, dict, service_key(item_class));
        wr_field_from_dict(&w, dict, kSecAttrAccount);
        wr_field_from_dict(&w, dict, kSecAttrLabel);
        wr_field_from_dict(&w, dict, kSecAttrAccessGroup);
        if (secret != NULL && CFGetTypeID(secret) == CFDataGetTypeID()) {
            wr_field_bytes(&w, CFDataGetBytePtr((CFDataRef)secret),
                           (size_t)CFDataGetLength((CFDataRef)secret));
        } else if (secret != NULL) {
            /* Present but not data: anomaly, fail the pack. (A missing
             * secret packs as empty, preserving the old behavior for a
             * just-deleted race.) The CFData bytes themselves are
             * framework-owned and deliberately not wiped here. */
            w.failed = 1;
        } else {
            wr_field_bytes(&w, "", 0);
        }
    }
    packed = finish_pack(&w);
    CFRelease(result);
    return packed;
}

int32_t blood_osx_keychain_set(int32_t item_class, const uint8_t *service,
                               size_t service_len, const uint8_t *account,
                               size_t account_len, const uint8_t *label,
                               size_t label_len, const uint8_t *access_group,
                               size_t access_group_len,
                               const uint8_t *secret, size_t secret_len) {
    CFStringRef cf_service;
    CFStringRef cf_account;
    CFStringRef cf_label;
    CFStringRef cf_group = NULL;
    CFDataRef cf_secret;
    CFMutableDictionaryRef add_query;
    OSStatus status;

    if (class_ref(item_class) == NULL || service == NULL || service_len == 0 ||
        account == NULL || account_len == 0 ||
        (label_len > 0 && label == NULL) ||
        (access_group_len > 0 && access_group == NULL) ||
        (secret_len > 0 && secret == NULL) ||
        has_nul(service, service_len) || has_nul(account, account_len) ||
        has_nul(label, label_len) || has_nul(access_group, access_group_len)) {
        return ST_INVALID;
    }
    cf_service = make_cfstring(service, service_len);
    cf_account = make_cfstring(account, account_len);
    cf_label = make_cfstring(label, label_len);
    if (access_group_len > 0) {
        cf_group = make_cfstring(access_group, access_group_len);
    }
    if (cf_service == NULL || cf_account == NULL || cf_label == NULL ||
        (access_group_len > 0 && cf_group == NULL)) {
        if (cf_service != NULL) {
            CFRelease(cf_service);
        }
        if (cf_account != NULL) {
            CFRelease(cf_account);
        }
        if (cf_label != NULL) {
            CFRelease(cf_label);
        }
        if (cf_group != NULL) {
            CFRelease(cf_group);
        }
        return oom_status();
    }
    /* Secret copy owned by the wiping allocator: releasing cf_secret
     * below volatile-zeroes and frees the plaintext copy. */
    cf_secret = make_secret_data(secret, secret_len);
    if (cf_secret == NULL) {
        CFRelease(cf_service);
        CFRelease(cf_account);
        CFRelease(cf_label);
        if (cf_group != NULL) {
            CFRelease(cf_group);
        }
        return oom_status();
    }

    /* Upsert: try SecItemAdd first; on errSecDuplicateItem fall back to
     * SecItemUpdate so re-setting an item replaces its secret (and label)
     * instead of failing. */
    add_query = base_query(item_class, cf_service, cf_account);
    if (add_query == NULL) {
        CFRelease(cf_service);
        CFRelease(cf_account);
        CFRelease(cf_label);
        if (cf_group != NULL) {
            CFRelease(cf_group);
        }
        CFRelease(cf_secret);
        return oom_status();
    }
    CFDictionarySetValue(add_query, kSecAttrLabel, cf_label);
    if (cf_group != NULL) {
        CFDictionarySetValue(add_query, kSecAttrAccessGroup, cf_group);
    }
    CFDictionarySetValue(add_query, kSecValueData, cf_secret);
    status = SecItemAdd(add_query, NULL);
    CFRelease(add_query);

    if (status == errSecDuplicateItem) {
        CFMutableDictionaryRef query =
            base_query(item_class, cf_service, cf_account);
        CFMutableDictionaryRef update = CFDictionaryCreateMutable(
            kCFAllocatorDefault, 0, &kCFTypeDictionaryKeyCallBacks,
            &kCFTypeDictionaryValueCallBacks);
        if (query == NULL || update == NULL) {
            if (query != NULL) {
                CFRelease(query);
            }
            if (update != NULL) {
                CFRelease(update);
            }
            CFRelease(cf_service);
            CFRelease(cf_account);
            CFRelease(cf_label);
            if (cf_group != NULL) {
                CFRelease(cf_group);
            }
            CFRelease(cf_secret);
            return oom_status();
        }
        /* The access group belongs in the update dictionary (the values
         * to change), not the query (the match criteria): putting it in
         * the query made a re-set with a different group either miss
         * (NotFound) or silently keep the old group. The match query
         * stays (class, service, account) — via base_query it already
         * carries kSecUseDataProtectionKeychain, where groups live.
         * A non-empty group thus replaces the stored one; an empty
         * group ("") sets nothing on update and leaves any existing
         * group in place (on add, "" means no group). */
        if (cf_group != NULL) {
            CFDictionarySetValue(update, kSecAttrAccessGroup, cf_group);
        }
        CFDictionarySetValue(update, kSecValueData, cf_secret);
        CFDictionarySetValue(update, kSecAttrLabel, cf_label);
        status = SecItemUpdate(query, update);
        CFRelease(query);
        CFRelease(update);
    }

    CFRelease(cf_service);
    CFRelease(cf_account);
    CFRelease(cf_label);
    if (cf_group != NULL) {
        CFRelease(cf_group);
    }
    CFRelease(cf_secret);
    return map_status(status);
}

int32_t blood_osx_keychain_delete(int32_t item_class, const uint8_t *service,
                                  size_t service_len, const uint8_t *account,
                                  size_t account_len) {
    CFStringRef cf_service;
    CFStringRef cf_account;
    CFMutableDictionaryRef query;
    OSStatus status;

    if (class_ref(item_class) == NULL || service == NULL || service_len == 0 ||
        account == NULL || account_len == 0 ||
        has_nul(service, service_len) || has_nul(account, account_len)) {
        return ST_INVALID;
    }
    cf_service = make_cfstring(service, service_len);
    cf_account = make_cfstring(account, account_len);
    if (cf_service == NULL || cf_account == NULL) {
        if (cf_service != NULL) {
            CFRelease(cf_service);
        }
        if (cf_account != NULL) {
            CFRelease(cf_account);
        }
        return oom_status();
    }
    query = base_query(item_class, cf_service, cf_account);
    CFRelease(cf_service);
    CFRelease(cf_account);
    if (query == NULL) {
        return oom_status();
    }
    /* Limit to one match: for internet passwords the query carries only
     * (server, account) — protocol/port/path are unset — so without a
     * limit SecItemDelete could remove several distinct entries, and
     * with it an arbitrary one. Documented in the README. */
    CFDictionarySetValue(query, kSecMatchLimit, kSecMatchLimitOne);
    status = SecItemDelete(query);
    CFRelease(query);
    return map_status(status);
}

int32_t blood_osx_keychain_list(int32_t item_class, const uint8_t *filter,
                                size_t filter_len, uint8_t *out,
                                size_t out_cap) {
    CFStringRef cf_filter = NULL;
    CFMutableDictionaryRef query;
    CFTypeRef result = NULL;
    OSStatus status;
    writer_t w;
    int32_t packed;

    if (class_ref(item_class) == NULL ||
        (filter_len > 0 && filter == NULL) || (out_cap > 0 && out == NULL) ||
        has_nul(filter, filter_len)) {
        return ST_INVALID;
    }
    if (filter_len > 0) {
        cf_filter = make_cfstring(filter, filter_len);
        if (cf_filter == NULL) {
            return oom_status();
        }
    }
    /* Attributes-only query: kSecReturnAttributes with kSecMatchLimitAll,
     * and deliberately no kSecReturnData, so listing never reads secrets. */
    query = base_query(item_class, cf_filter, NULL);
    if (cf_filter != NULL) {
        CFRelease(cf_filter);
    }
    if (query == NULL) {
        return oom_status();
    }
    CFDictionarySetValue(query, kSecMatchLimit, kSecMatchLimitAll);
    CFDictionarySetValue(query, kSecReturnAttributes, kCFBooleanTrue);

    status = SecItemCopyMatching(query, &result);
    CFRelease(query);

    if (status != errSecSuccess && status != errSecItemNotFound) {
        /* Release a result populated despite the failure status. */
        if (result != NULL) {
            CFRelease(result);
        }
        return map_status(status);
    }

    w.buf = out;
    w.cap = out_cap;
    w.pos = 0;
    w.overflow = 0;
    w.failed = 0;
    wr_u32(&w, 0); /* total_len placeholder */
    if (status == errSecItemNotFound) {
        /* No matches: a successful empty listing, not an error. */
        wr_u32(&w, 0);
        packed = finish_pack(&w);
        if (result != NULL) {
            CFRelease(result);
        }
        return packed;
    }
    if (result == NULL || CFGetTypeID(result) != CFArrayGetTypeID()) {
        /* A success with a non-array (e.g. a single dictionary priced as
         * MatchLimitOne by mistake) is an anomaly, not an empty listing. */
        if (result != NULL) {
            CFRelease(result);
        }
        return ST_PROTOCOL;
    }
    {
        CFArrayRef array = (CFArrayRef)result;
        CFIndex count = CFArrayGetCount(array);
        CFIndex i;
        if (count < 0 || count > (CFIndex)UINT32_MAX) {
            CFRelease(result);
            return ST_PROTOCOL;
        }
        wr_u32(&w, (uint32_t)count);
        for (i = 0; i < count; i++) {
            const void *entry = CFArrayGetValueAtIndex(array, i);
            if (entry != NULL &&
                CFGetTypeID(entry) == CFDictionaryGetTypeID()) {
                CFDictionaryRef dict = (CFDictionaryRef)entry;
                wr_field_from_dict(&w, dict, service_key(item_class));
                wr_field_from_dict(&w, dict, kSecAttrAccount);
                wr_field_from_dict(&w, dict, kSecAttrLabel);
                wr_field_from_dict(&w, dict, kSecAttrAccessGroup);
            } else {
                /* A non-dictionary row is an anomaly; fail the pack
                 * rather than emitting a phantom ("","","","") row. */
                w.failed = 1;
                break;
            }
        }
    }
    packed = finish_pack(&w);
    CFRelease(result);
    return packed;
}
