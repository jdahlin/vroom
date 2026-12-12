#ifndef VCC_HOST_CONNECTION_H
#define VCC_HOST_CONNECTION_H
/* port::connection_peer_closed for POSIX: readable with nothing to read is EOF. */
#include <poll.h>
#include <sys/socket.h>

namespace port
{

/* the peer closed fd (a negative fd is never closed) */
inline bool connection_peer_closed(int fd)
{
    pollfd pf = {.fd = fd, .events = POLLIN, .revents = 0};
    char c = 0;

    return fd >= 0 && poll(&pf, 1, 0) == 1 &&
           recv(fd, &c, 1, MSG_PEEK | MSG_DONTWAIT) == 0;
}

} // namespace port
#endif
