/*
 * The client end of a vccd connection, as the driver sees it: whether the
 * peer has closed it.  <host/connection.h> implements it (poll + recv on
 * POSIX; Windows has no vccd client yet, so nothing is ever gone).
 */
#ifndef VCC_PORT_CONNECTION_H
#define VCC_PORT_CONNECTION_H
#include <host/connection.h>
#endif
