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
 * 7 buffer too small, negative = raw OSStatus for KeychainError.SystemError.
 *
 * No secret byte is ever copied into a diagnostic; error paths return
 * only the numeric status.
 */
#include <Security/Security.h>
#include <CoreFoundation/CoreFoundation.h>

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
    default:
        return (int32_t)status;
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
    if (len > 0) {
        memcpy(w->buf + w->pos, data, len);
    }
    w->pos += len;
}

static void wr_field_bytes(writer_t *w, const void *data, size_t len) {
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
    tmp = (char *)malloc((size_t)max_bytes + 1);
    if (tmp == NULL) {
        wr_field_bytes(w, "", 0);
        return;
    }
    if (!CFStringGetBytes(text, CFRangeMake(0, len), kCFStringEncodingUTF8, 0,
                          false, (uint8_t *)tmp, max_bytes, &used)) {
        free(tmp);
        wr_field_bytes(w, "", 0);
        return;
    }
    wr_field_bytes(w, tmp, (size_t)used);
    free(tmp);
}

static void wr_field_from_dict(writer_t *w, CFDictionaryRef dict,
                               const void *key) {
    const void *value = CFDictionaryGetValue(dict, key);
    wr_field_cfstring(w, value);
}

static int32_t finish_pack(writer_t *w) {
    if (w->overflow) {
        if (w->cap >= 4) {
            uint32_t need = (uint32_t)w->pos;
            w->buf[0] = (uint8_t)(need & 0xffu);
            w->buf[1] = (uint8_t)((need >> 8) & 0xffu);
            w->buf[2] = (uint8_t)((need >> 16) & 0xffu);
            w->buf[3] = (uint8_t)((need >> 24) & 0xffu);
        }
        return ST_BUFFER_TOO_SMALL;
    }
    /* Back-fill total_len at offset 0. */
    if (w->cap >= 4) {
        uint32_t total = (uint32_t)w->pos;
        w->buf[0] = (uint8_t)(total & 0xffu);
        w->buf[1] = (uint8_t)((total >> 8) & 0xffu);
        w->buf[2] = (uint8_t)((total >> 16) & 0xffu);
        w->buf[3] = (uint8_t)((total >> 24) & 0xffu);
    }
    return ST_OK;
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
     * CFRelease unconditionally; never hand back a CFSTR constant. */
    return CFStringCreateWithBytes(kCFAllocatorDefault,
                                   len > 0 ? bytes : (const uint8_t *)"",
                                   len, kCFStringEncodingUTF8, false);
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
     * Security.framework keychain query works, without any UI prompt and
     * without touching secret data. Any other status (locked keychain,
     * auth failure) reports unavailable instead of prompting. */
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
        return ST_INVALID;
    }
    query = base_query(item_class, cf_service, cf_account);
    CFRelease(cf_service);
    CFRelease(cf_account);
    if (query == NULL) {
        return ST_INVALID;
    }
    CFDictionarySetValue(query, kSecMatchLimit, kSecMatchLimitOne);
    CFDictionarySetValue(query, kSecReturnData, kCFBooleanTrue);
    CFDictionarySetValue(query, kSecReturnAttributes, kCFBooleanTrue);

    status = SecItemCopyMatching(query, &result);
    CFRelease(query);
    if (status != errSecSuccess) {
        return map_status(status);
    }

    w.buf = out;
    w.cap = out_cap;
    w.pos = 0;
    w.overflow = 0;
    wr_u32(&w, 0); /* total_len placeholder */
    wr_u32(&w, (uint32_t)item_class);
    if (result != NULL && CFGetTypeID(result) == CFDictionaryGetTypeID()) {
        CFDictionaryRef dict = (CFDictionaryRef)result;
        const void *secret = CFDictionaryGetValue(dict, kSecValueData);
        wr_field_from_dict(&w, dict, service_key(item_class));
        wr_field_from_dict(&w, dict, kSecAttrAccount);
        wr_field_from_dict(&w, dict, kSecAttrLabel);
        wr_field_from_dict(&w, dict, kSecAttrAccessGroup);
        if (secret != NULL && CFGetTypeID(secret) == CFDataGetTypeID()) {
            wr_field_bytes(&w, CFDataGetBytePtr((CFDataRef)secret),
                           (size_t)CFDataGetLength((CFDataRef)secret));
        } else {
            wr_field_bytes(&w, "", 0);
        }
    } else {
        wr_field_bytes(&w, "", 0);
        wr_field_bytes(&w, "", 0);
        wr_field_bytes(&w, "", 0);
        wr_field_bytes(&w, "", 0);
        wr_field_bytes(&w, "", 0);
    }
    packed = finish_pack(&w);
    if (result != NULL) {
        CFRelease(result);
    }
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
        return ST_INVALID;
    }
    cf_secret = CFDataCreate(kCFAllocatorDefault,
                             secret_len > 0 ? secret : (const uint8_t *)"",
                             secret_len);
    if (cf_secret == NULL) {
        CFRelease(cf_service);
        CFRelease(cf_account);
        CFRelease(cf_label);
        if (cf_group != NULL) {
            CFRelease(cf_group);
        }
        return ST_INVALID;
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
        return ST_INVALID;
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
            return ST_INVALID;
        }
        if (cf_group != NULL) {
            CFDictionarySetValue(query, kSecAttrAccessGroup, cf_group);
        }
        CFDictionarySetValue(update, kSecValueData, cf_secret);
        CFDictionarySetValue(update, kSecAttrLabel, cf_label);
        status = SecItemUpdate(query, update, NULL);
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
        return ST_INVALID;
    }
    query = base_query(item_class, cf_service, cf_account);
    CFRelease(cf_service);
    CFRelease(cf_account);
    if (query == NULL) {
        return ST_INVALID;
    }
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

    if (class_ref(item_class) == NULL || has_nul(filter, filter_len)) {
        return ST_INVALID;
    }
    if (filter_len > 0) {
        cf_filter = make_cfstring(filter, filter_len);
        if (cf_filter == NULL) {
            return ST_INVALID;
        }
    }
    /* Attributes-only query: kSecReturnAttributes with kSecMatchLimitAll,
     * and deliberately no kSecReturnData, so listing never reads secrets. */
    query = base_query(item_class, cf_filter, NULL);
    if (cf_filter != NULL) {
        CFRelease(cf_filter);
    }
    if (query == NULL) {
        return ST_INVALID;
    }
    CFDictionarySetValue(query, kSecMatchLimit, kSecMatchLimitAll);
    CFDictionarySetValue(query, kSecReturnAttributes, kCFBooleanTrue);

    status = SecItemCopyMatching(query, &result);
    CFRelease(query);

    w.buf = out;
    w.cap = out_cap;
    w.pos = 0;
    w.overflow = 0;
    wr_u32(&w, 0); /* total_len placeholder */
    if (status == errSecItemNotFound) {
        /* No matches: a successful empty listing, not an error. */
        wr_u32(&w, 0);
        return finish_pack(&w);
    }
    if (status != errSecSuccess) {
        return map_status(status);
    }
    if (result != NULL && CFGetTypeID(result) == CFArrayGetTypeID()) {
        CFArrayRef array = (CFArrayRef)result;
        CFIndex count = CFArrayGetCount(array);
        CFIndex i;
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
                wr_field_bytes(&w, "", 0);
                wr_field_bytes(&w, "", 0);
                wr_field_bytes(&w, "", 0);
                wr_field_bytes(&w, "", 0);
            }
        }
    } else {
        wr_u32(&w, 0);
    }
    packed = finish_pack(&w);
    if (result != NULL) {
        CFRelease(result);
    }
    return packed;
}
