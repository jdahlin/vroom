/*
 * make-quote.h: a file name as a makefile writes it.
 *
 * Purpose: a depfile's targets, for -MQ and for the target that no option names.
 * Boundary: the front end's, since -MT gives a target already written so.
 */
#ifndef VCC_COMMAND_MAKE_QUOTE_H
#define VCC_COMMAND_MAKE_QUOTE_H

#include <string_view>

#include "vroom/storage.h"

namespace command
{

/* `name` itself when it has nothing to quote; else a copy in `storage` */
std::string_view make_quote(vroom::Storage &storage, std::string_view name);

} // namespace command
#endif
