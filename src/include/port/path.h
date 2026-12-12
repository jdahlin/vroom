/*
 * Path text, where the host's separators differ: port::path_is_absolute(p)
 * and port::path_last_separator(p) (the last '/' or, on Windows, '\\'; null
 * if none).  <host/path.h> implements them.  Code that splits or classifies a
 * path asks here instead of looking for '/' itself.
 */
#ifndef VCC_PORT_PATH_H
#define VCC_PORT_PATH_H
#include <host/path.h>
#endif
