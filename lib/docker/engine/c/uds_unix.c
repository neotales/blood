/* uds_unix: Unix-domain-socket transport for the Docker Engine client
 * (Linux and macOS).
 *
 * One short-lived AF_UNIX/SOCK_STREAM connection carries one complete
 * HTTP/1.1 request (the request encoder emits `Connection: close`):
 * connect, write the full request, read the response until EOF, close.
 *
 * ABI shared with c/uds_stub.c (Windows) and the Blood side in
 * src/uds.blood:
 *   - `blood_docker_uds_supported()` returns 1 on Unix, 0 elsewhere.
 *   - `blood_docker_uds_round_trip(path, path_len, req, req_len, out,
 *     out_cap)` returns the number of response bytes written to `out`
 *     (>= 0) on success. On failure it returns a negative status:
 *       -1 unsupported        -2 invalid argument (empty/NUL/over-long
 *                                socket path, bad buffer)
 *       -3 connect failed     -4 send failed
 *       -5 receive failed     -7 output buffer too small
 *     For -7 the first four bytes of `out` (when `out_cap >= 4`) hold
 *     the required response length as a little-endian u32, so the
 *     caller retries with a right-sized buffer — the same protocol
 *     lib/win/cred uses. The shim drains the response to EOF before
 *     reporting -7, counting the true total.
 *
 * The file descriptor is closed on every path, success or failure;
 * the socket path is never copied into a diagnostic.
 */
#if defined(__linux__)
#define _DEFAULT_SOURCE 1
#define _POSIX_C_SOURCE 200809L
#endif

#include <errno.h>
#include <signal.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <sys/un.h>
#include <unistd.h>

#define BLOOD_DOCKER_UDS_OK 0
#define BLOOD_DOCKER_UDS_UNSUPPORTED (-1)
#define BLOOD_DOCKER_UDS_INVALID (-2)
#define BLOOD_DOCKER_UDS_CONNECT_FAILED (-3)
#define BLOOD_DOCKER_UDS_SEND_FAILED (-4)
#define BLOOD_DOCKER_UDS_RECV_FAILED (-5)
#define BLOOD_DOCKER_UDS_BUFFER_TOO_SMALL (-7)

int32_t blood_docker_uds_supported(void) { return 1; }

static int has_nul(const uint8_t *bytes, size_t len) {
    size_t i;
    for (i = 0; i < len; i++) {
        if (bytes[i] == 0) {
            return 1;
        }
    }
    return 0;
}

static void write_required_len(uint8_t *out, size_t out_cap, uint64_t need) {
    if (out == NULL || out_cap < 4) {
        return;
    }
    out[0] = (uint8_t)(need & 0xffu);
    out[1] = (uint8_t)((need >> 8) & 0xffu);
    out[2] = (uint8_t)((need >> 16) & 0xffu);
    out[3] = (uint8_t)((need >> 24) & 0xffu);
}

int32_t blood_docker_uds_round_trip(const uint8_t *path, size_t path_len,
                                    const uint8_t *req, size_t req_len,
                                    uint8_t *out, size_t out_cap) {
    struct sockaddr_un addr;
    int fd;
    size_t sent = 0;
    size_t total = 0;
    int overflow = 0;
    uint8_t scratch[8192];

    if (path == NULL || path_len == 0 || path_len >= sizeof(addr.sun_path) ||
        has_nul(path, path_len)) {
        return BLOOD_DOCKER_UDS_INVALID;
    }
    if (req_len > 0 && req == NULL) {
        return BLOOD_DOCKER_UDS_INVALID;
    }
    if (out == NULL) {
        return BLOOD_DOCKER_UDS_INVALID;
    }

    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    memcpy(addr.sun_path, path, path_len);
    /* addr was zeroed, so sun_path[path_len] stays NUL. */

    fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) {
        return BLOOD_DOCKER_UDS_CONNECT_FAILED;
    }

    if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
        close(fd);
        return BLOOD_DOCKER_UDS_CONNECT_FAILED;
    }

    /* A peer that closes early must fail this call, not kill the
     * process with SIGPIPE. */
    (void)signal(SIGPIPE, SIG_IGN);

    while (sent < req_len) {
        ssize_t n = send(fd, req + sent, req_len - sent, 0);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            close(fd);
            return BLOOD_DOCKER_UDS_SEND_FAILED;
        }
        if (n == 0) {
            close(fd);
            return BLOOD_DOCKER_UDS_SEND_FAILED;
        }
        sent += (size_t)n;
    }
    /* No half-close here: the request is complete by Content-Length,
     * and the daemon answers then closes (`Connection: close`). A
     * SHUT_WR makes Go's HTTP server treat the client as gone and
     * abort the request with status 499. */

    for (;;) {
        ssize_t n;
        if (!overflow && total < out_cap) {
            n = recv(fd, out + total, out_cap - total, 0);
        } else {
            /* Buffer full: keep draining to EOF/count the true size. */
            overflow = 1;
            n = recv(fd, scratch, sizeof(scratch), 0);
        }
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            close(fd);
            return BLOOD_DOCKER_UDS_RECV_FAILED;
        }
        if (n == 0) {
            break;
        }
        if (overflow) {
            total += (size_t)n;
        } else {
            total += (size_t)n;
            if (total == out_cap) {
                /* Exactly full: the next iteration probes with the
                 * scratch buffer to learn whether the response ended
                 * precisely here or continues past the buffer. */
                overflow = 1;
                /* Bytes already in `out` are the first out_cap bytes;
                 * extra bytes counted from here on add to `total`. */
            }
        }
    }

    close(fd);
    if (overflow && total > out_cap) {
        write_required_len(out, out_cap, (uint64_t)total);
        return BLOOD_DOCKER_UDS_BUFFER_TOO_SMALL;
    }
    if (total > 2147483647u) {
        /* The Blood side caps buffers far below this; never let the
         * success length overflow the i32 return. */
        write_required_len(out, out_cap, (uint64_t)total);
        return BLOOD_DOCKER_UDS_BUFFER_TOO_SMALL;
    }
    return (int32_t)total;
}
