/*
 * x86-builtins.h: what a front end asks about clang's x86 builtins
 * (arch/x64/codegen/simd.cpp has their tables).
 */
#ifndef ARCH_X64_X86_BUILTINS_H
#define ARCH_X64_X86_BUILTINS_H

#include <stddef.h>

#include "arch/x64/x86features.h"

namespace codegen
{

/* whether the target features have, those of the command line, include the
   ones builtin name needs ("aes" for __builtin_ia32_aesenc128); true for a
   name that needs none.  As clang's __has_builtin */
bool x86_builtin_available(const char *name, size_t length,
                           const X86Features &have);

} // namespace codegen

#endif
