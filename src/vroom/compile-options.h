/*
 * compile-options.h: a job in the words of the layers that do its work.
 *
 * Purpose: the one place that translates the library's vocabulary into the
 * options of the preprocessor, the front ends and the code generator, which are
 * older than it.
 * Boundary: translates and decides nothing: every choice was made by the
 * resolvers (options.h).  What this returns points into the job, `storage` and itself.
 */
#ifndef VCC_VROOM_COMPILE_OPTIONS_H
#define VCC_VROOM_COMPILE_OPTIONS_H

#include "common/buffer.h"
#include "common/vector.h"
#include "compile-target.h"
#include "frontend/cplusplus/c/cc.h"
#include "frontend/cplusplus/compile.h"
#include "frontend/pp/pp.h"
#include "frontend/rust/compile.h"
#include "precompiled-header.h"
#include "vroom/plan.h"
#include "vroom/storage.h"

namespace vroom
{

/* the source's bytes, when the front end is not to read them from its path */
struct SourceText {
    const char *text = nullptr;
    size_t size = 0;
};

/* where a layer puts what is no object */
struct LayerOutputs {
    const common::MessageSink *messages = nullptr;
    /* scratch files, for layers that have no other way out; -1: nothing that
       the job asks for is written there */
    int assembly = -1;
    int listing = -1; /* what developers ask to see */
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
    std::string_view first_lines; /* HeaderBoundary's; before it too */
    pp::Opts options = {};
    common::Buffer macros = {}; /* predefined, then the command's actions */
    size_t macros_size = 0;     /* of them, without the padding */
    List<const char *> directories, frameworks, embed_directories;
    cplusplus::FrontEndOptions front_end; /* a C++ source's */
    common::vector<const char *> absent;  /* each from malloc */
    /* the differences from ExpectedDiagnostics; -1: not compared (yet) */
    int unexpected = -1;
};

void preprocessor_setup(const CompileJob &job, const CompileTarget &target,
                        const SourceText &source, const LayerOutputs &outputs,
                        Storage &storage, PreprocessorSetup &setup);

/* the code generator's.  `emit`: 0 none, 1 assembly, 2 an object */
cc::Options generator_options(const CompileJob &job,
                              const CompileTarget &target,
                              const PreprocessorSetup &setup,
                              const LayerOutputs &outputs, int emit,
                              Storage &storage);

cplusplus::CompileOptions cxx_options(const CompileJob &job,
                                      const PreprocessorSetup &setup,
                                      const SourceText &source,
                                      const LayerOutputs &outputs,
                                      Storage &storage);

rust::CompileOptions rust_options(const CompileJob &job,
                                  const CompileTarget &target,
                                  const SourceText &source,
                                  const LayerOutputs &outputs,
                                  Storage &storage);

/* the kernel's error() calls that folding left are dropped */
bool is_kernel(const CompileJob &job);

/* the source as messages name it */
const char *source_name(const CompileJob &job, Storage &storage);

} // namespace vroom
#endif
