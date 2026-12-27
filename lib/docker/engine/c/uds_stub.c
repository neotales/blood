/* uds stub for Windows.
 *
 * Docker Engine over a named pipe is a different transport and outside
 * this package's scope, so on Windows the Unix-socket layer reports
 * "unsupported" and `blood_docker_uds_supported()` returns 0. The
 * signatures match c/uds_unix.c exactly, so the Blood side links
 * unchanged on every OS.
 *
 * Status codes (shared with uds_unix.c): open-send returns an fd
 * (>= 0) or -1 unsupported, -2 invalid argument, -3 connect failed,
 * -4 send failed; recv returns a byte count (> 0, 0 at EOF) or -2/-5;
 * close returns 0.
 */
#include <stddef.h>
#include <stdint.h>

#define BLOOD_DOCKER_UDS_UNSUPPORTED (-1)

int32_t blood_docker_uds_supported(void) { return 0; }

int32_t blood_docker_uds_open_send(const uint8_t *path, size_t path_len,
                                   const uint8_t *req, size_t req_len) {
    (void)path;
    (void)path_len;
    (void)req;
    (void)req_len;
    return BLOOD_DOCKER_UDS_UNSUPPORTED;
}

int32_t blood_docker_uds_open_send_timeout(const uint8_t *path,
                                           size_t path_len,
                                           const uint8_t *req,
                                           size_t req_len,
                                           int32_t timeout_sec) {
    (void)path;
    (void)path_len;
    (void)req;
    (void)req_len;
    (void)timeout_sec;
    return BLOOD_DOCKER_UDS_UNSUPPORTED;
}

int32_t blood_docker_uds_recv(int32_t fd, uint8_t *out, size_t out_cap) {
    (void)fd;
    (void)out;
    (void)out_cap;
    return BLOOD_DOCKER_UDS_UNSUPPORTED;
}

int32_t blood_docker_uds_close(int32_t fd) {
    (void)fd;
    return BLOOD_DOCKER_UDS_UNSUPPORTED;
}
