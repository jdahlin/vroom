#ifndef VCC_HOST_CONNECTION_H
#define VCC_HOST_CONNECTION_H
/* port::connection_peer_closed for Windows: there is no vccd client, so no connection to close. */

namespace port
{

inline bool connection_peer_closed(int)
{
    return false;
}

} // namespace port
#endif
