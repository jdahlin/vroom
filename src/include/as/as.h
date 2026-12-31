#ifndef VCC_AS_H
#define VCC_AS_H
/*
 * as: a GNU-as-compatible assembler (LLVM MC's semantics) for arm64 and x86-64, writing into an ElfObj
 * (obj/obj.h).  The CPU is the object's machine.  One as_context per thread, reused across objects;
 * failures are reported as a message, never a crash.  The module's files are listed by as_SRC in
 * src/CMakeLists.txt and are the module `as`: internal.cppm has what they share.
 */
#include <stddef.h>
#include <stdint.h>
#include "common/message.h"
#include "obj/obj.h"
#include "common/path-prefix.h"

namespace as
{

struct Context;

as::Context *as_new();
/* Assemble preprocessed text (no NUL needed) into o, which is reset first.
 * name is used for messages; dir resolves relative .incbin paths (NULL =
 * cwd).  Returns 0 on success; on error *msg points at a message. */
int run(as::Context *a, obj::ElfObj *o, const char *text, size_t len,
        const char *name, const char **msg);

/* A persistent assembler for a TU whose text arrives in pieces (the code
 * generator: directives and inline asm, with machine code emitted straight
 * into the same ElfObj in between).  See as.c. */
void as_begin(as::Context *a, obj::ElfObj *o, const char *name);
int snippet_assemble(as::Context *a, const char *text,
                     size_t len); /* 0, or -1 (as_message_get) */
int as_end(as::Context *a);
const char *message_get(const as::Context *a);
int is_failed(const as::Context *a);
uint32_t
fragment_current(const as::Context *a); /* current frag (section, subsection) */
uint32_t symbol_by_name(as::Context *a, const char *name,
                        size_t len); /* find or create, as an operand would */
obj::ElfVal
symbol_value(as::Context *a, uint32_t y,
             int64_t c); /* sym + c, .set variables substituted, folded */
int label_define_symbol(as::Context *a,
                        uint32_t y); /* define sym at the current position */

/* DWARF version of the line table (clang -c's -dwarf-version=N): 0 is the target's default,
 * 4 for COFF (MinGW) and 5 otherwise; a .file 0 makes it 5 as in MC */
void dwarf_version_set(as::Context *a, int version);
/* --noexecstack: an ELF object says that it needs no executable stack
   (.note.GNU-stack) */
void no_executable_stack_set(as::Context *a, bool on);
/* -mmark-bti-property: an arm64 ELF object says that its indirect branches
   end at BTI instructions (.note.gnu.property), unless the source says what
   the object has itself */
void branch_targets_marked_set(as::Context *a, bool on);
/* -g as clang -c of a .s: the line table knows the compilation directory (cc1as's
 * -fdebug-compilation-dir with -debug-info-kind), and a source without .file N gets MC's debug
 * information for assembler sources (a row per instruction, a compile unit with a DW_TAG_label per
 * label, .debug_aranges); NULL: no -g.  `prefixes` (which live as long): what its paths are shown
 * with */
void debug_directory_set(
    as::Context *a, const char *dir,
    common::VspanRange<const common::PathPrefix> prefixes = {});
/* .incbin puts nothing in the object: for one whose symbols alone are read (codegen/link-unit.cpp) */
void included_bytes_omit(as::Context *a, bool omit);
/* that compile unit's DW_AT_producer (cc1as's -dwarf-debug-producer); NULL: "vcc" */
void dwarf_producer_set(as::Context *a, const char *producer);
/* who takes the messages, each with its place, until this is called again;
   NULL: warnings are written to stderr, and errors are *msg alone */
void message_sink_set(as::Context *a, const common::MessageSink *sink);
/* directory for relative .incbin paths (NULL: the process cwd) */
void include_directory_set(as::Context *a, const char *dir);
/* Apple's assembler dialect (as vcc -S and clang write it for Mach-O) as the
 * GNU/ELF one as_run parses, line for line: the inverse of the emitter's
 * darwin_text (sections, x@PAGEOFF, Lname, .private_extern, ';' comments).
 * Returns malloc'ed text (padded: 64 zero bytes after *outn). */
char *macho_dialect_translate(const char *t, size_t n, size_t *outn);

/* statements run (after macro/loop expansion) and their bytes, cumulative */
void statistics_get(const as::Context *a, uint64_t *stmts, uint64_t *bytes);

/* HACK: what one function added to the object, kept for others that differ in their symbols alone */
struct HackAssembled;
struct HackAssembling {
    uint32_t fragment, items, fixups, frames, instructions, align;
    uint64_t at;
};
HackAssembling hack_assembling_begin(as::Context *a);
/* `names`: the symbols that differ; `own` is the function.  NULL: it is not kept */
const HackAssembled *hack_assembling_end(as::Context *a, const HackAssembling &was, uint32_t own,
                                         const uint32_t *names, uint32_t count);
int hack_assembled_add(as::Context *a, const HackAssembled *was, uint32_t own, const uint32_t *names);

extern int trace_level;

} // namespace as
#endif
