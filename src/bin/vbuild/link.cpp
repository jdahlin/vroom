// A link edge's driver command without the driver: the line clang gives ld for
// a Linux x86-64 program (its crt objects and libraries), run by vlink in
// `vbuild --link ARGS`.  What it has no rule for fails the edge: vbuild never
// runs another compiler.
#include <dirent.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "port/fd.h"
#include "ld/ld.h"
#include "vbuild.h"

namespace vbuild
{
namespace
{

#if defined(__linux__) && defined(__x86_64__)
bool starts_with(const std::string &s, const char *prefix)
{
    return s.rfind(prefix, 0) == 0;
}

// an option that changes nothing in a link of objects
bool compile_only_option(const std::string &a)
{
    if (starts_with(a, "-flto") || starts_with(a, "-fsanitize") ||
        starts_with(a, "-fprofile") || starts_with(a, "-fopenmp") ||
        a == "-m32")
        return false;
    for (const char *p :
         {"-O", "-g", "-f", "-m", "-W", "-std=", "-D", "-I", "-U"}) {
        if (starts_with(a, p))
            return true;
    }
    return a == "-w" || a == "-pipe";
}

// the newest GCC installation's directory (crtbegin.o, libgcc), or empty
std::string gcc_directory()
{
    const std::string base = "/usr/lib/gcc/x86_64-linux-gnu";
    int newest = 0;
    DIR *d = opendir(base.c_str());
    if (!d)
        return std::string();
    while (dirent *e = readdir(d))
        newest = std::max(newest, std::atoi(e->d_name));
    closedir(d);
    if (!newest)
        return std::string();
    return base + "/" + std::to_string(newest);
}
#endif

int refuse(const std::string &what)
{
    std::fprintf(stderr, "vbuild: error: cannot link: %s\n", what.c_str());
    return 1;
}

#if defined(__linux__) && defined(__x86_64__)
// a path as a depfile spells it (make's escapes)
std::string depfile_escape(const std::string &path)
{
    std::string out;
    for (char c : path) {
        if (c == ' ' || c == '#')
            out += '\\';
        if (c == '$')
            out += '$';
        out += c;
    }
    return out;
}

// the file a -lNAME in one of the command's own -L directories names, for the
// depfile; empty for a system library
std::string user_library(const std::string &name,
                         const std::vector<std::string> &directories)
{
    std::vector<std::string> files = {"lib" + name + ".so",
                                      "lib" + name + ".a"};
    if (name[0] == ':')
        files = {name.substr(1)};
    for (const std::string &d : directories) {
        for (const std::string &f : files) {
            std::string path = d + "/" + f;
            if (!port::path_access(path.c_str(), port::ACCESS_READ))
                return path;
        }
    }
    return std::string();
}
#endif

} // namespace

// A response file's words, as the drivers read it: split at white space, with
// quotes and backslashes; every other character is itself
bool expand_response_files(const std::vector<std::string> &in,
                           std::vector<std::string> *out,
                           const std::string &dir, int depth)
{
    for (const std::string &a : in) {
        if (a.size() < 2 || a[0] != '@') {
            out->push_back(a);
            continue;
        }
        std::string path = a.substr(1);
        if (!dir.empty() && path[0] != '/')
            path = dir + "/" + path;
        std::ifstream f(path);
        if (!f || depth >= 64)
            return false;
        std::string text{std::istreambuf_iterator<char>(f), {}};
        std::vector<std::string> words;
        std::string word;
        bool have = false;
        char quote = 0;
        for (size_t i = 0; i < text.size(); i++) {
            char c = text[i];
            if (c == '\\' && i + 1 < text.size()) {
                word += text[++i];
                have = true;
            } else if (quote) {
                if (c == quote)
                    quote = 0;
                else
                    word += c;
            } else if (c == '\'' || c == '"') {
                quote = c;
                have = true;
            } else if (std::isspace(static_cast<unsigned char>(c))) {
                if (have)
                    words.push_back(word);
                word.clear();
                have = false;
            } else {
                word += c;
                have = true;
            }
        }
        if (have)
            words.push_back(word);
        // a response file may name others
        if (!expand_response_files(words, out, dir, depth + 1))
            return false;
    }
    return true;
}

// argv: vbuild --link COMPILER ARGS
int link_driver(int argc, char **argv)
{
#if defined(__linux__) && defined(__x86_64__)
    if (argc < 3)
        return refuse("no command");
    std::string driver = argv[2];
    bool cxx = driver.find("++") != std::string::npos;
    std::vector<std::string> args;
    if (!expand_response_files(std::vector<std::string>(argv + 3, argv + argc),
                               &args))
        return refuse("a response file is missing");

    std::string out = "a.out", depfile, library = "-lstdc++";
    std::vector<std::string> inputs, linker, objects;
    // the command's own -L, searched before the system's, and what -l names
    std::vector<std::string> directories, libraries;
    bool pie = true, threads = false;
    // a -L or -l from -Wl, or -Xlinker takes the next such argument
    char operand_of = 0;
    // one argument meant for the linker (-Wl, and -Xlinker)
    auto pass = [&](const std::string &a) {
        if (starts_with(a, "--dependency-file=")) {
            depfile = a.substr(std::strlen("--dependency-file="));
            return;
        }
        if (operand_of == 'L') {
            directories.push_back(a);
            operand_of = 0;
            return;
        }
        if (operand_of == 'l') {
            operand_of = 0;
            libraries.push_back(a);
            inputs.push_back("-l" + a);
            return;
        }
        if (a == "-L" || a == "-l") {
            operand_of = a[1];
            return;
        }
        // (the -L go before the system's, below)
        if (starts_with(a, "-L")) {
            directories.push_back(a.substr(2));
            return;
        }
        inputs.push_back(a);
        // the files the linker reads that these name
        for (const char *p :
             {"--version-script=", "--dynamic-list=", "--script="}) {
            if (starts_with(a, p))
                objects.push_back(a.substr(std::strlen(p)));
        }
        if (starts_with(a, "-l"))
            libraries.push_back(a.substr(2));
        else if (!a.empty() && a[0] != '-')
            objects.push_back(a);
    };
    for (size_t i = 0; i < args.size(); i++) {
        const std::string &a = args[i];
        bool more = i + 1 < args.size();
        if (a == "-o" && more) {
            out = args[++i];
        } else if (a == "-Xlinker" && more) {
            pass(args[++i]);
        } else if (starts_with(a, "-Wl,")) {
            size_t from = 4;
            while (from <= a.size()) {
                size_t to = std::min(a.find(',', from), a.size());
                pass(a.substr(from, to - from));
                from = to + 1;
            }
        } else if (a == "-pie" || a == "-no-pie") {
            pie = a == "-pie";
        } else if (a == "-pthread") {
            threads = true;
        } else if (a == "-rdynamic") {
            inputs.push_back("--export-dynamic");
        } else if (starts_with(a, "-stdlib=")) {
            if (a == "-stdlib=libc++")
                library = "-lc++";
        } else if (a == "-L" && more) {
            directories.push_back(args[++i]);
        } else if (starts_with(a, "-L")) {
            directories.push_back(a.substr(2));
        } else if (a == "-l" && more) {
            libraries.push_back(args[++i]);
            inputs.push_back("-l" + libraries.back());
        } else if (starts_with(a, "-l")) {
            libraries.push_back(a.substr(2));
            inputs.push_back(a);
        } else if (a.empty() || a[0] != '-') {
            size_t dot = a.rfind('.');
            std::string suffix;
            if (dot != std::string::npos)
                suffix = a.substr(dot);
            for (const char *s : {".c", ".cc", ".cpp", ".cxx", ".S", ".s"}) {
                if (suffix == s)
                    return refuse("a source file in a link: " + a);
            }
            inputs.push_back(a);
            objects.push_back(a);
        } else if (!compile_only_option(a) && !starts_with(a, "-fuse-ld=")) {
            return refuse("unsupported option " + a);
        }
    }

    if (operand_of)
        return refuse("a -L or -l without its operand");

    std::string gcc = gcc_directory();
    if (gcc.empty())
        return refuse("no GCC installation under /usr/lib/gcc");
    const std::string lib = "/usr/lib/x86_64-linux-gnu";
    linker = {"vld",
              "-z",
              "relro",
              "--hash-style=gnu",
              "--eh-frame-hdr",
              "--dynamic-linker",
              "/lib64/ld-linux-x86-64.so.2",
              "-o",
              out};
    std::string start = "/crt1.o", begin = "/crtbegin.o", end = "/crtend.o";
    if (pie) {
        linker.push_back("-pie");
        start = "/Scrt1.o";
        begin = "/crtbeginS.o";
        end = "/crtendS.o";
    }
    linker.push_back(lib + start);
    linker.push_back(lib + "/crti.o");
    linker.push_back(gcc + begin);
    for (const std::string &d : directories)
        linker.push_back("-L" + d);
    linker.push_back("-L" + gcc);
    linker.push_back("-L" + lib);
    linker.push_back("-L/usr/lib64");
    linker.push_back("-L/usr/lib");
    linker.insert(linker.end(), inputs.begin(), inputs.end());
    if (cxx) {
        linker.push_back(library);
        linker.push_back("-lm");
    }
    linker.push_back("-lgcc_s");
    linker.push_back("-lgcc");
    if (threads)
        linker.push_back("-lpthread");
    linker.push_back("-lc");
    linker.push_back("-lgcc_s");
    linker.push_back("-lgcc");
    linker.push_back(gcc + end);
    linker.push_back(lib + "/crtn.o");

    std::vector<char *> a;
    for (std::string &s : linker)
        a.push_back(s.data());
    a.push_back(nullptr);
    int status =
        ld::ld_main(int(linker.size()), a.data(), port::CURRENT_DIR, stderr);
    // CMake reads the link's dependencies back; without them it links again
    if (!status && !depfile.empty()) {
        std::ofstream d(depfile, std::ios::trunc);
        d << depfile_escape(out) << ':';
        for (const std::string &o : objects)
            d << ' ' << depfile_escape(o);
        for (const std::string &name : libraries) {
            std::string file = user_library(name, directories);
            if (!file.empty())
                d << ' ' << depfile_escape(file);
        }
        d << '\n';
        d.close();
        // without it the next build records no dependencies
        if (!d) {
            std::fprintf(stderr, "vbuild: error: cannot write %s\n",
                         depfile.c_str());
            return 1;
        }
    }
    return status;
#else
    (void)argc;
    (void)argv;
    return refuse("only Linux x86-64 links are done here");
#endif
}

} // namespace vbuild
