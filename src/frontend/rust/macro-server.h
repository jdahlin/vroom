/*
 * macro-server.h: procedural macros (reference.procedural-macros): the programs
 * that --crate-type=proc-macro makes (macro-program.cpp has what is sent), run
 * beside the compiler, which gives them the tokens of a call and answers what
 * they ask of it.
 */
#ifndef VCC_FRONTEND_RUST_MACRO_SERVER_H
#define VCC_FRONTEND_RUST_MACRO_SERVER_H

#include "macros.h"

namespace rust
{

/* starts the program at path; root, the crate's module, has its macros.
   false: it did not start, which is reported */
bool start_macros(Unit &unit, const char *path, Module *root);
void end_macros(Unit &unit);
/* those of another process are started when a macro of theirs is called */
void forget_macros(Unit &unit);

/* a call at `call` of m, which is a program's: the tokens it becomes, without
   an End.  first: #[m(first)], before the item.  length: the call's, or 0: only
   its name's is known.  user: the module it is in.  false: there are none, which is reported */
bool call_macro(Unit &unit, const Module &user, const MacroRules &m,
                List<Token> first, List<Token> given, Location call,
                uint32_t length, OwnedArray<Token> &out);

/* the tokens of a text, which lives as long as the program: each is at its
   offset in it.  false: it has an error, which `why` is given */
bool tokens_in_text(Unit &unit, std::string_view text, Tokenizing how,
                    OwnedArray<Token> &out, Name *why = nullptr);

/* quote.cpp: proc_macro's quote!(given) */
bool quote(Unit &unit, const MacroRules &macro, List<Token> given,
           Location call, OwnedArray<Token> &out);

} // namespace rust
#endif
