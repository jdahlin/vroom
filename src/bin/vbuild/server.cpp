// `vbuild --compile COMPILER ARGS`: vbuild again, running the compiler it has
// linked in; `vbuild --compile-each LIST JOBS`: many times, on threads.
#include "vbuild.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>
#include <vector>

#include "driver/driver.h"
#include "port/task.h"

namespace vbuild
{

// argv: vbuild --compile COMPILER ARGS
int compile_driver(int argc, char **argv)
{
    driver::Environment env{};
    env.outfd = 1;
    env.errfd = 2;
    std::vector<std::string> args;
    if (!expand_response_files(std::vector<std::string>(argv + 2, argv + argc),
                               &args)) {
        std::fprintf(stderr, "vbuild: error: a response file is missing\n");
        return 1;
    }
    std::vector<char *> a;
    for (std::string &s : args)
        a.push_back(s.data());
    a.push_back(nullptr);
    return driver::job_run(int(args.size()), a.data(), &env);
}

static void compile_one(void *compiles, size_t k)
{
    std::vector<std::string> args;
    if (!expand_response_files(
            (*static_cast<std::vector<std::vector<std::string>> *>(
                compiles))[k],
            &args))
        return;
    std::vector<char *> a;
    for (std::string &s : args)
        a.push_back(s.data());
    a.push_back(nullptr);
    driver::Environment env{};
    env.outfd = 1;
    env.errfd = 2;
    driver::job_run(int(args.size()), a.data(), &env);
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
    int jobs = std::max(std::atoi(argv[3]), 1);
    port::task_budget_set(jobs);
    port::task_parallel_for(compiles.size(), jobs, compile_one, &compiles, 0);
    return 0;
}

} // namespace vbuild
