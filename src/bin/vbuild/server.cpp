// `vbuild --compile COMPILER ARGS`: vbuild again, running the compiler it has
// linked in.
#include "vbuild.h"

#include <cstdio>
#include <string>
#include <vector>

#include "driver/driver.h"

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

} // namespace vbuild
