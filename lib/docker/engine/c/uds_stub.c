/* uds stub for Windows.
 *
 * Docker Engine over a named pipe is a different transport and outside
 * this package's scope, so on Windows the Unix-socket layer reports
 * "unsupported" and `blood_docker_uds_supported()` returns 0. The
 * signatures match c/uds_unix.c exactly, so the Blood side links
 * unchanged on every OS.
 *
 * Status codes (shared with uds_unix.c): >= 0 is the number of response
 * bytes written; -1 unsupported, -2 invalid argument, -3 connect
 * failed, -4 send failed, -5 receive failed, -7 output buffer too
 * small (the first four bytes of the output buffer then hold the
 * required size, little-endian).
 */
#include <stddef.h>
#include <stdint.h>

#define BLOOD_DOCKER_UDS_UNSUPPORTED (-1)

int32_t blood_docker_uds_supported(void) { return 0; }

int32_t blood_docker_uds_round_trip(const uint8_t *path, size_t path_len,
                                    const uint8_t *req, size_t req_len,
                                    uint8_t *out, size_t out_cap) {
    (void)path;
    (void)path_len;
    (void)req;
    (void)req_len;
    (void)out;
    (void)out_cap;
    return BLOOD_DOCKER_UDS_UNSUPPORTED;
}
