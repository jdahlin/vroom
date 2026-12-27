// The file a group of compiles is given beyond their commands' own
// (boundary-server.cpp, "Added"; doc/PLAN-header-sharing.md HS5): the library
// headers that the group's sources include, each by the name they include it
// by, in the order they reach them.
//
// What a source reaches is the compiler's own answer: its dependencies, from
// the last build's log or from the command run with -M.  A file of those that
// lies under the directory the group's sources share is the project's, and
// its `#include <X>` lines are read as text: X goes to the file when a file
// the source reached ends in /X (the line was not under a false condition)
// and enough of the group's sources have it.
//
// The choice is about speed alone.  A header that should not be there costs
// the server its reading; whether a compile may take the server's result is
// decided for each compile, by what it reached (boundary-server.cpp).
#include "vbuild.h"
#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <fstream>
#include <functional>
#include <map>
#include <mutex>
#include <set>
#include <spawn.h>
#include <sstream>
#include <sys/stat.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>

extern char **environ;

namespace vbuild
{

namespace
{

std::string absolute(const std::string &cwd, const std::string &path)
{
    if (!path.empty() && path[0] == '/')
        return canonicalize_path(path);
    if (!cwd.empty())
        return canonicalize_path(cwd + "/" + path);
    char here[4096];
    if (!getcwd(here, sizeof here))
        return path;
    return canonicalize_path(std::string(here) + "/" + path);
}

// The X of each `#include <X>` line of a file
std::vector<std::string> angle_includes(const std::string &path)
{
    std::vector<std::string> found;
    std::ifstream file(path);
    std::string line;
    while (std::getline(file, line)) {
        size_t at = line.find_first_not_of(" \t");
        if (at == std::string::npos || line[at] != '#')
            continue;
        at = line.find_first_not_of(" \t", at + 1);
        if (at == std::string::npos || line.compare(at, 7, "include") != 0)
            continue;
        at = line.find_first_not_of(" \t", at + 7);
        if (at == std::string::npos || line[at] != '<')
            continue;
        size_t end = line.find('>', at);
        if (end != std::string::npos && end > at + 1)
            found.push_back(line.substr(at + 1, end - at - 1));
    }
    return found;
}

// A compile's words as the command that only lists what it reads, into
// `depfile`
std::vector<std::string> listing_command(const std::vector<std::string> &argv,
                                         const std::string &depfile)
{
    std::vector<std::string> words = {"vbuild", "--compile"};
    for (size_t i = 0; i < argv.size(); i++) {
        const std::string &word = argv[i];
        if (word == "-o" || word == "-MF" || word == "-MT" || word == "-MQ") {
            i++;
            continue;
        }
        if (word == "-c" || word == "-MD" || word == "-MMD")
            continue;
        words.push_back(word);
    }
    words.insert(words.end(), {"-M", "-MF", depfile});
    return words;
}

// What the compile of `scan` reaches, by running it
void reached_by_running(const PrefixScan &scan, const std::string &depfile,
                        std::vector<std::string> *reached)
{
    std::vector<std::string> words = listing_command(scan.argv, depfile);
    std::vector<char *> argv;
    for (std::string &word : words)
        argv.push_back(word.data());
    argv.push_back(nullptr);
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    for (int fd = 0; fd < 3; fd++)
        posix_spawn_file_actions_addopen(&actions, fd, "/dev/null", O_RDWR, 0);
    if (!scan.cwd.empty())
        posix_spawn_file_actions_addchdir_np(&actions, scan.cwd.c_str());
    pid_t pid = 0;
    int error = posix_spawn(&pid, "/proc/self/exe", &actions, nullptr,
                            argv.data(), environ);
    posix_spawn_file_actions_destroy(&actions);
    if (error != 0)
        return;
    int status = 0;
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
    }
    // (one that fails names what it got to: a header not made yet)
    read_depfile(depfile, reached);
    unlink(depfile.c_str());
}

// The directory all the sources are under, "" when it is not two levels deep
std::string shared_directory(const std::vector<PrefixScan> &scans)
{
    std::string shared;
    for (size_t i = 0; i < scans.size(); i++) {
        std::string source = absolute(scans[i].cwd, scans[i].source);
        std::string directory = source.substr(0, source.rfind('/') + 1);
        if (i == 0) {
            shared = directory;
            continue;
        }
        size_t same = 0;
        while (same < shared.size() && same < directory.size() &&
               shared[same] == directory[same])
            same++;
        shared.resize(shared.rfind('/', same) + 1);
        if (same < shared.size())
            shared.resize(shared.rfind('/', same - 1) + 1);
    }
    if (std::count(shared.begin(), shared.end(), '/') < 3)
        return std::string();
    return shared;
}

} // namespace

std::string choose_prefix(const std::vector<PrefixScan> &scans, int jobs,
                          const std::string &under)
{
    // (a scan runs in its compile's directory)
    std::string directory = absolute(std::string(), under);
    mkdir(directory.c_str(), 0777);
    // what each source reaches
    std::vector<std::vector<std::string>> reached(scans.size());
    std::atomic<size_t> next{0};
    std::vector<std::thread> workers;
    size_t count = std::min<size_t>(size_t(std::max(jobs, 1)), scans.size());
    for (size_t w = 0; w < count; w++)
        workers.emplace_back([&, w]() {
            for (size_t i = next++; i < scans.size(); i = next++) {
                reached[i] = scans[i].known;
                if (reached[i].empty())
                    reached_by_running(scans[i],
                                       directory + "/scan-" +
                                           std::to_string(getpid()) + "-" +
                                           std::to_string(w) + ".d",
                                       &reached[i]);
                for (std::string &path : reached[i])
                    path = absolute(scans[i].cwd, path);
            }
        });
    for (std::thread &worker : workers)
        worker.join();

    // the names the project's files include them by, per source
    std::string project = shared_directory(scans);
    std::map<std::string, std::vector<std::string>> includes_of;
    std::map<std::string, size_t> sources_with;
    // ... and where in what those sources reach each comes, summed (0: first)
    std::map<std::string, double> place;
    for (size_t i = 0; i < scans.size(); i++) {
        std::set<std::string> names;
        std::vector<std::string> files = {
            absolute(scans[i].cwd, scans[i].source)};
        if (!project.empty())
            for (const std::string &path : reached[i])
                if (path.compare(0, project.size(), project) == 0)
                    files.push_back(path);
        for (const std::string &file : files) {
            auto known = includes_of.find(file);
            if (known == includes_of.end())
                known = includes_of.emplace(file, angle_includes(file)).first;
            names.insert(known->second.begin(), known->second.end());
        }
        for (const std::string &name : names) {
            std::string tail = "/" + name;
            bool has = false;
            size_t at = 0;
            for (const std::string &path : reached[i]) {
                at++;
                // (a project's own file named in angle brackets is not a
                // library's)
                has = path.size() > tail.size() &&
                      path.compare(path.size() - tail.size(), tail.size(),
                                   tail) == 0 &&
                      (project.empty() ||
                       path.compare(0, project.size(), project) != 0);
                if (has)
                    break;
            }
            if (has) {
                sources_with[name]++;
                place[name] += double(at) / double(reached[i].size());
            }
        }
    }

    // those that ten sources have, or half of a smaller group, in the order
    // the sources reach them themselves: what a header declares only when
    // no earlier one has (glibc's pid_t, va_list) is then declared, in the
    // file, by the header that declares it in most of the compiles
    size_t enough = std::min<size_t>(10, (scans.size() + 1) / 2);
    std::vector<std::pair<double, std::string>> chosen;
    for (const auto &[name, sources] : sources_with)
        if (sources >= enough)
            chosen.emplace_back(place[name] / double(sources), name);
    if (chosen.empty())
        return std::string();
    std::sort(chosen.begin(), chosen.end());
    std::string text;
    for (const auto &[order, name] : chosen)
        text += "#include <" + name + ">\n";
    char hash[32];
    std::snprintf(hash, sizeof hash, "%016zx", std::hash<std::string>()(text));
    std::string path = directory + "/prefix-" + hash + ".h";
    std::ifstream before(path);
    std::stringstream had;
    had << before.rdbuf();
    if (!before || had.str() != text) {
        std::ofstream file(path);
        file << text;
        if (!file)
            return std::string();
    }
    return path;
}

} // namespace vbuild
