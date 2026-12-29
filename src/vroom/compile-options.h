/*
 * compile-options.h: a job in the words of the layers that do its work.
 *
 * Purpose: the one place that translates the library's vocabulary into the
 * options of the preprocessor, the front ends and the code generator, which are
 * older than it.
 * Boundary: translates and decides nothing: every choice was made by the
 * resolvers (options.h).  The C++ front end and the warnings are asked in
 * clang's words, since that is what they read; no other part of the library has
 * any.  What this returns points into the job, `storage` and itself.
 */
#ifndef VCC_VROOM_COMPILE_OPTIONS_H
#define VCC_VROOM_COMPILE_OPTIONS_H

#include "common/buffer.h"
#include "common/vector.h"
#include "compile-target.h"
#include "frontend/c/cc.h"
#include "frontend/cplusplus/compile.h"
#include "frontend/pp/pp.h"
#include "frontend/rust/compile.h"
#include "precompiled-header.h"
#include "vroom/plan.h"
#include "vroom/storage.h"

namespace vroom
{

template <class T> using List = common::Owned<common::vector<T>>;

/* the source's bytes, when the front end is not to read them from its path */
struct SourceText {
    const char *text = nullptr;
    size_t size = 0;
};

/* the scratch files that a layer writes to, which has no other way out */
struct ScratchFiles {
    int messages = -1; /* text for people */
    int output = -1;   /* assembly */
    int listing = -1;  /* what developers ask to see */
};

/* The preprocessor's options.  Not copied or moved: the options point into the
   lists, and the preprocessor keeps the options' address */
struct PreprocessorSetup {
    PreprocessorSetup() = default;
    PreprocessorSetup(const PreprocessorSetup &) = delete;
    PreprocessorSetup &operator=(const PreprocessorSetup &) = delete;
    ~PreprocessorSetup();

    /* what the source begins with, in place of a precompiled header; to be set
       before preprocessor_setup */
    HeaderLayers layers;
    pp::Opts options = {};
    common::Buffer macros = {}; /* predefined, then the command's actions */
    size_t macros_size = 0;     /* of them, without the padding */
    List<const char *> directories, frameworks, embed_directories;
    List<const char *> warnings;         /* the choices, as -W words */
    List<const char *> cxx_arguments;    /* the C++ front end's words */
    common::vector<const char *> absent; /* each from malloc */
};

void preprocessor_setup(const CompileJob &job, const CompileTarget &target,
                        const SourceText &source, const ScratchFiles &scratch,
                        Storage &storage, PreprocessorSetup &setup);

/* the code generator's.  `emit`: 0 none, 1 assembly, 2 an object */
cc::Options generator_options(const CompileJob &job,
                              const CompileTarget &target,
                              const PreprocessorSetup &setup,
                              const ScratchFiles &scratch, int emit,
                              Storage &storage);

CplusplusCompileOptions cxx_options(const CompileJob &job,
                                    const PreprocessorSetup &setup,
                                    const SourceText &source,
                                    const ScratchFiles &scratch,
                                    Storage &storage);

rust::CompileOptions rust_options(const CompileJob &job,
                                  const CompileTarget &target,
                                  const SourceText &source,
                                  const ScratchFiles &scratch,
                                  Storage &storage);

/* the source as messages name it */
const char *source_name(const CompileJob &job, Storage &storage);

} // namespace vroom
#endif
