/* Unix implementation of the is_elevated native interface (Linux/macOS).
 * The shared ABI is declared in c/is_elevated.h. */
#if defined(__linux__)
#define _DEFAULT_SOURCE 1
#define _POSIX_C_SOURCE 200809L
#endif

#include "is_elevated.h"

#include <stdint.h>
#include <sys/types.h>
#include <unistd.h>

int64_t blood_is_elevated_check(void) {
    return blood_is_elevated_pack(geteuid() == 0 ? 1 : 0, 0);
}

int64_t blood_is_elevated_euid(void) {
    return (int64_t)geteuid();
}

int64_t blood_is_elevated_uid(void) {
    return (int64_t)getuid();
}
