/*
 * @FILE response files, as GNU ld, lld and llvm-ar read them.
 *
 *   vresponse_files_expand(&argc, &argv, dirfd, &keep)
 *       replaces each @FILE argument (after argv[0]) by FILE's words: blanks
 *       separate them; '...', "..." and \ quote; recursively, at most 64 files.
 *       FILE is relative to dirfd.  An @FILE that cannot be read stays as it is.
 *       Returns whether any argument started with @ (argc/argv unchanged if not).
 *       The new vector and its words are in keep, for its owner to release.
 */
#ifndef VCC_COMMON_RESPONSE_FILES_H
#define VCC_COMMON_RESPONSE_FILES_H

#include "common/block-arena.h"
#include "port/fd.h"
#include <stdbool.h>

namespace common
{

bool response_files_expand(int *pargc, char ***pargv, port::Dir dirfd,
                           common::BlockArena<> *keep);

} // namespace common
#endif
