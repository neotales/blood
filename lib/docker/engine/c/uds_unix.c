/* uds_unix: Unix-domain-socket transport for the Docker Engine client
 * (Linux and macOS).
 *
 * One short-lived AF_UNIX/SOCK_STREAM connection carries one complete
 * HTTP/1.1 request (the request encoder emits `Connection: close`).
 * The ABI is split into open/connect/send, recv, and close steps so
 * the Blood side sends the request exactly once and then loops on
 * recv into a growable buffer bounded by its own cap. There is no
 * buffer-too-small retry: a dispatched (possibly mutating) request
 * is never resent on a second connection.
 *
 * ABI shared with c/uds_stub.c (Windows) and the Blood side in
 * src/uds.blood:
 *   - `blood_docker_uds_supported()` returns 1 on Unix, 0 elsewhere.
 *   - `blood_docker_uds_open_send(path, path_len, req, req_len)`
 *     connects, writes the full request, and returns the socket fd
 *     (>= 0) on success, or a negative status: -1 unsupported,
 *     -2 invalid argument (empty/NUL/over-long socket path, bad
 *     buffer), -3 connect failed, -4 send failed.
 *   - `blood_docker_uds_open_send_timeout(path, path_len, req,
 *     req_len, timeout_sec)` is `open_send` with a caller-chosen
 *     per-operation timeout in seconds (`<= 0` selects the 30 s
 *     default), for long-running endpoints (`build`, `pull`, `wait`)
 *     that must not hard-fail at 30 s.
 *   - `blood_docker_uds_recv(fd, out, out_cap)` performs one recv:
 *     > 0 bytes read (0 is EOF), -2 invalid argument, -5 receive
 *     failed.
 *   - `blood_docker_uds_close(fd)` closes the fd and returns 0 (or
 *     -2 for a negative fd).
 *
 * Hardening:
 *   - The socket is opened close-on-exec (`SOCK_CLOEXEC` where
 *     available, `FD_CLOEXEC` otherwise) so the fd never leaks into
 *     forked children.
 *   - Send/receive timeouts (`SO_SNDTIMEO`/`SO_RCVTIMEO`) bound every
 *     operation, so a stalled daemon cannot hang the caller forever.
 *   - Writes use `MSG_NOSIGNAL` on Linux and `SO_NOSIGPIPE` on macOS
 *     instead of mutating the process-global SIGPIPE disposition.
 *   - No length is ever truncated to 32 bits: recv reports are
 *     bounded by the caller's chunk size, and the caller enforces
 *     the overall response cap while reading.
 *
 * The fd is owned by the caller after a successful open-send; the
 * socket path is never copied into a diagnostic.
 */
#if defined(__linux__)
#define _DEFAULT_SOURCE 1
#define _POSIX_C_SOURCE 200809L
#endif

#include <errno.h>
#include <fcntl.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/types.h>
#include <sys/un.h>
#include <unistd.h>

#define BLOOD_DOCKER_UDS_UNSUPPORTED (-1)
#define BLOOD_DOCKER_UDS_INVALID (-2)
#define BLOOD_DOCKER_UDS_CONNECT_FAILED (-3)
#define BLOOD_DOCKER_UDS_SEND_FAILED (-4)
#define BLOOD_DOCKER_UDS_RECV_FAILED (-5)

/* Per-operation socket timeout in seconds (connect/send/recv). */
#define BLOOD_DOCKER_UDS_TIMEOUT_SEC 30

#if defined(__linux__)
#define BLOOD_DOCKER_UDS_SEND_FLAGS MSG_NOSIGNAL
#else
#define BLOOD_DOCKER_UDS_SEND_FLAGS 0
#endif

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

static int set_timeouts(int fd, int timeout_sec) {
    struct timeval tv;
    tv.tv_sec = timeout_sec > 0 ? timeout_sec : BLOOD_DOCKER_UDS_TIMEOUT_SEC;
    tv.tv_usec = 0;
    if (setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv)) != 0) {
        return -1;
    }
    if (setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv)) != 0) {
        return -1;
    }
#ifdef SO_NOSIGPIPE
    {
        int on = 1;
        if (setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof(on)) != 0) {
            return -1;
        }
    }
#endif
    return 0;
}

static int32_t open_send_impl(const uint8_t *path, size_t path_len,
                              const uint8_t *req, size_t req_len,
                              int timeout_sec) {
    struct sockaddr_un addr;
    int fd;
    size_t sent = 0;

    if (path == NULL || path_len == 0 || path_len >= sizeof(addr.sun_path) ||
        has_nul(path, path_len)) {
        return BLOOD_DOCKER_UDS_INVALID;
    }
    if (req_len > 0 && req == NULL) {
        return BLOOD_DOCKER_UDS_INVALID;
    }

    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    memcpy(addr.sun_path, path, path_len);
    /* addr was zeroed, so sun_path[path_len] stays NUL. */

#if defined(SOCK_CLOEXEC)
    fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
#else
    fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd >= 0) {
        int flags = fcntl(fd, F_GETFD);
        if (flags < 0 || fcntl(fd, F_SETFD, flags | FD_CLOEXEC) != 0) {
            close(fd);
            return BLOOD_DOCKER_UDS_CONNECT_FAILED;
        }
    }
#endif
    if (fd < 0) {
        return BLOOD_DOCKER_UDS_CONNECT_FAILED;
    }
    if (set_timeouts(fd, timeout_sec) != 0) {
        close(fd);
        return BLOOD_DOCKER_UDS_CONNECT_FAILED;
    }

    /* Retry connect on EINTR, matching the send/recv loops below: a
     * signal interrupting a restarted syscall must not fail the round
     * trip spuriously. */
    for (;;) {
        if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) == 0) {
            break;
        }
        if (errno != EINTR) {
            close(fd);
            return BLOOD_DOCKER_UDS_CONNECT_FAILED;
        }
    }

    /* Send the whole request exactly once. A peer that closes early
     * fails this call (EPIPE via MSG_NOSIGNAL / SO_NOSIGPIPE) without
     * touching the process-global SIGPIPE disposition. No half-close
     * here: the request is complete by Content-Length, and the
     * daemon answers then closes (`Connection: close`). A SHUT_WR
     * makes Go's HTTP server treat the client as gone and abort the
     * request with status 499. */
    while (sent < req_len) {
        ssize_t n = send(fd, req + sent, req_len - sent,
                         BLOOD_DOCKER_UDS_SEND_FLAGS);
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
    return (int32_t)fd;
}

int32_t blood_docker_uds_open_send(const uint8_t *path, size_t path_len,
                                   const uint8_t *req, size_t req_len) {
    return open_send_impl(path, path_len, req, req_len, 0);
}

int32_t blood_docker_uds_open_send_timeout(const uint8_t *path,
                                           size_t path_len,
                                           const uint8_t *req,
                                           size_t req_len,
                                           int32_t timeout_sec) {
    return open_send_impl(path, path_len, req, req_len, (int)timeout_sec);
}

int32_t blood_docker_uds_recv(int32_t fd, uint8_t *out, size_t out_cap) {
    ssize_t n;
    if (fd < 0 || out == NULL || out_cap == 0 || out_cap > 2147483647u) {
        return BLOOD_DOCKER_UDS_INVALID;
    }
    for (;;) {
        n = recv(fd, out, out_cap, 0);
        if (n < 0 && errno == EINTR) {
            continue;
        }
        break;
    }
    if (n < 0) {
        return BLOOD_DOCKER_UDS_RECV_FAILED;
    }
    return (int32_t)n;
}

int32_t blood_docker_uds_close(int32_t fd) {
    if (fd < 0) {
        return BLOOD_DOCKER_UDS_INVALID;
    }
    close(fd);
    return 0;
}
