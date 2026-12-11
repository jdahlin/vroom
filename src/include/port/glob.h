/*
 * Shell pattern matching: port::glob_match(pattern, name) is true when name
 * matches pattern as fnmatch(pattern, name, 0) says (* ? [set] and \ quoting).
 * <host/glob.h> implements it.
 */
#ifndef VCC_PORT_GLOB_H
#define VCC_PORT_GLOB_H
#include <host/glob.h>
#endif
