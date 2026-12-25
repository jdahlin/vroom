/* sema2-corpus.h: the C++20 sources sema2 is held to, for the sema2-claims suite: clang's tests (suite-sema2.cpp) and
   cxx-run's programs (suite-sema2-programs.cpp), each with its command line. */
#ifndef VTEST_SEMA2_CORPUS_H
#define VTEST_SEMA2_CORPUS_H

#include "suite.h"

namespace vtest_suite
{

struct CorpusFile {
    char *name = nullptr;
    char *directory = nullptr; /* where it is compiled */
    char *path = nullptr;
    common::vector<char *>
        args; /* its options, without the file or an output */
};

struct Corpus {
    common::vector<CorpusFile> files;
};

/* the C++20 runs of clang's tests that clang's oracle has; false (and a line on stderr) when they are not here */
bool corpus_add_clang_tests(const Host &h, Corpus *corpus);
/* cxx-run's C++20 programs, their C++ units one by one */
void corpus_add_programs(const Host &h, const Options &o, Corpus *corpus);

/* clang's resource include directory, which the oracle was recorded with; none: nullptr */
char *clang_resource_find();

} // namespace vtest_suite

#endif
