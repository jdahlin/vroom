/* The host process interface must preserve argument boundaries and exit code: a negative status, whose
   Windows code is above every error's, is no crash. */
#include <array>
#include <stdio.h>
#include <string.h>
#include "port/process.h"

static auto first = std::to_array("pretend name\\");
static auto plain = std::to_array("plain");
static auto empty = std::to_array("");
static auto spaces = std::to_array("two words");
static auto quote = std::to_array("a\"b");
static auto slash_quote = std::to_array("a\\\"b");
static auto trailing = std::to_array("trailing\\");
static auto multiple = std::to_array("two\\\\");
static auto slash_space = std::to_array("x\\ y");

static auto negative = std::to_array("negative");

int main(int argc, char **argv)
{
    if (argc == 2 && !strcmp(argv[1], negative.data()))
        return -21;
    if (argc > 1) {
        std::array<const char *, 8> expected = {
            plain.data(),    empty.data(),    spaces.data(),   quote.data(),
            slash_quote.data(), trailing.data(), multiple.data(), slash_space.data()};
        if (argc != 9 || strcmp(argv[0], first.data()))
            return 10;
        for (size_t i = 0; i < expected.size(); ++i)
            if (strcmp(argv[i + 1], expected[i]))
                return 11 + static_cast<int>(i);
        return 37;
    }
    std::array<char *, 10> args = {
        first.data(), plain.data(),    empty.data(),    spaces.data(),
        quote.data(), slash_quote.data(), trailing.data(), multiple.data(),
        slash_space.data(), nullptr};
    int result = port::process_run(argv[0], args.data());
    if (result != 37) {
        printf("FAIL: child returned %d\n", result);
        return 1;
    }
    std::array<char *, 3> status = {argv[0], negative.data(), nullptr};
    port::ChildProcess child;
    port::ChildExit how;
    if (!port::process_start(argv[0], status.data(), &child) ||
        !port::process_wait(&child, 60000, &how))
        return 3;
    if (how.signal || (how.code & 255) != 235) {
        printf("FAIL: exit %d signal %d for status -21\n", how.code, how.signal);
        return 4;
    }
#if defined(_WIN32)
    /* A literal quote cannot be represented in the CRT's argv[0]. */
    auto invalid_first = std::to_array("bad\"name");
    std::array<char *, 2> invalid = {invalid_first.data(), nullptr};
    if (port::process_run(argv[0], invalid.data()) != 1)
        return 2;
    /* The Windows command-line limit includes the NUL. */
    std::array<char, 32768> too_long;
    memset(too_long.data(), 'x', too_long.size() - 1);
    too_long[too_long.size() - 1] = 0;
    std::array<char *, 3> large = {argv[0], too_long.data(), nullptr};
    if (port::process_run(argv[0], large.data()) != 1)
        return 2;
#endif
    puts("ok");
    return 0;
}
