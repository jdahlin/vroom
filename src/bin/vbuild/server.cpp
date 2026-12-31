// `vbuild --compile COMPILER ARGS`: vbuild again, running the compiler it has
// linked in; `vbuild --compile-each LIST JOBS`: many times, on threads.
#include "vbuild.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>
#include <vector>

#include "../driver/process-line.h"
#include "../v++/in-process.h"
#include "../v++/program.h"
#include "port/resources.h"
#include "port/task.h"

namespace vbuild
{

// argv: vbuild --compile COMPILER ARGS
int compile_driver(int argc, char **argv)
{
    port::stack_limit_raise(compile_stack);
    driver::ProcessLine process;
    driver::process_line_read(argc - 2, argv + 2, process);
    return vxx::program_run(process.line, {.process_ends = true});
}

static void compile_one(void *compiles, size_t k)
{
    std::vector<const char *> words;
    for (const std::string &word :
         (*static_cast<std::vector<std::vector<std::string>> *>(compiles))[k])
        words.push_back(word.c_str());
    vxx::words_run(int(words.size()), words.data(), {});
}

int compile_each(int, char **argv)
{
    std::ifstream list(argv[2], std::ios::binary);
    std::vector<std::vector<std::string>> compiles;
    std::string word;
    while (std::getline(list, word, '\0')) {
        compiles.emplace_back(size_t(std::atol(word.c_str())));
        for (std::string &one : compiles.back())
            if (!std::getline(list, one, '\0'))
                return 1;
    }
    port::stack_limit_raise(compile_stack);
    int jobs = std::max(std::atoi(argv[3]), 1);
    port::task_budget_set(jobs);
    port::task_parallel_for(compiles.size(), jobs, compile_one, &compiles, 0);
    return 0;
}

} // namespace vbuild
