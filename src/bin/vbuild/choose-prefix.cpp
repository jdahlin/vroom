// The file a group of compiles is given beyond their commands' own
// (boundary-server.cpp, "Added"; doc/PLAN-header-sharing.md HS5): the library
// headers that the group's sources include, each by the name they include it
// by, in the order they reach them.
//
// Which sources include a header is read off the text: the sources and the
// project's files they include (those under the directory the sources share),
// each read once, their conditions not evaluated.  That a compile really
// includes it, and where, is the compiler's own answer, for a few of the
// sources: their dependencies, from the last build's log or from the command
// run with -M.  A header no such compile reached (one for another system) is
// left out.
//
// The choice is about speed alone.  A header that should not be there costs
// the server its reading; whether a compile may take the server's result is
// decided for each compile, by what it reached (boundary-server.cpp).
#include "vbuild.h"
#include <algorithm>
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

struct Include {
    std::string name;
    bool angled = false;
};

// The #include lines of a file that name one
std::vector<Include> includes_in(const std::string &path)
{
    std::vector<Include> found;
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
        if (at == std::string::npos || (line[at] != '<' && line[at] != '"'))
            continue;
        char close = '"';
        if (line[at] == '<')
            close = '>';
        size_t end = line.find(close, at + 1);
        if (end != std::string::npos && end > at + 1)
            found.push_back({line.substr(at + 1, end - at - 1), close == '>'});
    }
    return found;
}

// The text of a group's sources and of the project's files they include
class ProjectText
{
  public:
    // the group's compiles have the same options and directory
    ProjectText(const PrefixScan &compile, std::string project)
        : project(std::move(project))
    {
        const std::vector<std::string> &argv = compile.argv;
        for (size_t i = 0; i < argv.size(); i++)
            for (const char *option : {"-iquote", "-isystem", "-I"}) {
                size_t length = std::strlen(option);
                if (argv[i].compare(0, length, option) != 0)
                    continue;
                std::string directory = argv[i].substr(length);
                if (directory.empty() && i + 1 < argv.size())
                    directory = argv[++i];
                Directory d;
                d.path = absolute(compile.cwd, directory);
                d.quoted_only = option[2] == 'q';
                directories.push_back(d);
                break;
            }
    }

    // The names in angle brackets that `source` includes, itself or through
    // the project's files, and that are not the project's
    std::set<std::string> library_names(const std::string &source)
    {
        std::set<std::string> names;
        std::set<const File *> seen;
        std::vector<const File *> open = {&read(source)};
        while (!open.empty()) {
            const File *file = open.back();
            open.pop_back();
            if (!seen.insert(file).second)
                continue;
            names.insert(file->library.begin(), file->library.end());
            for (const std::string &path : file->project)
                open.push_back(&read(path));
        }
        return names;
    }

  private:
    struct Directory {
        std::string path;
        bool quoted_only = false;
    };
    struct File {
        std::vector<std::string> library, project;
    };

    const File &read(const std::string &path)
    {
        auto [found, added] = files.try_emplace(path);
        File &file = found->second;
        if (!added)
            return file;
        std::string beside = path.substr(0, path.rfind('/'));
        for (const Include &include : includes_in(path)) {
            std::string to = project_file(include, beside);
            if (!to.empty())
                file.project.push_back(to);
            else if (include.angled)
                file.library.push_back(include.name);
        }
        return file;
    }

    // The project's file an #include in a file of directory `beside` names,
    // or empty
    std::string project_file(const Include &include, const std::string &beside)
    {
        if (project.empty())
            return std::string();
        if (!include.angled && exists(beside + "/" + include.name))
            return within(beside + "/" + include.name);
        for (const Directory &d : directories) {
            if (include.angled && d.quoted_only)
                continue;
            if (exists(d.path + "/" + include.name))
                return within(d.path + "/" + include.name);
        }
        return std::string();
    }

    std::string within(const std::string &path) const
    {
        std::string file = canonicalize_path(path);
        if (file.compare(0, project.size(), project) != 0)
            return std::string();
        return file;
    }

    bool exists(const std::string &path)
    {
        auto [found, added] = known.try_emplace(path, false);
        struct stat st;
        if (added)
            found->second = stat(path.c_str(), &st) == 0 && S_ISREG(st.st_mode);
        return found->second;
    }

    std::string project; // its directory, "" for none
    std::vector<Directory> directories;
    std::map<std::string, File> files;
    std::map<std::string, bool> known;
};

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

// How many compiles are asked whether they reach a header that their text
// includes
const size_t kAskedPerHeader = 4;

struct Asked {
    size_t compiles = 0; // asked
    size_t reached = 0;  // ... and it was among what they reach
    double place = 0;    // where in that, summed (0: first)
};

// Those of `names` that the compile of `scan` reaches: a library's file whose
// path ends in the name
void note_reached(const PrefixScan &scan,
                  const std::vector<std::string> &reached,
                  const std::set<std::string> &names,
                  const std::string &project,
                  std::map<std::string, Asked> *asked)
{
    std::vector<std::string> library;
    std::vector<size_t> at;
    for (size_t k = 0; k < reached.size(); k++) {
        std::string path = absolute(scan.cwd, reached[k]);
        if (!project.empty() && path.compare(0, project.size(), project) == 0)
            continue;
        library.push_back(path);
        at.push_back(k);
    }
    for (const std::string &name : names) {
        auto found = asked->find(name);
        if (found == asked->end())
            continue;
        std::string tail = "/" + name;
        for (size_t k = 0; k < library.size(); k++) {
            const std::string &path = library[k];
            if (path.size() <= tail.size() ||
                path.compare(path.size() - tail.size(), tail.size(), tail) != 0)
                continue;
            found->second.reached++;
            found->second.place += double(at[k]) / double(reached.size());
            break;
        }
    }
}

} // namespace

std::string choose_prefix(const std::vector<PrefixScan> &scans, int jobs,
                          const std::string &under)
{
    // (a scan runs in its compile's directory)
    std::string directory = absolute(std::string(), under);
    mkdir(directory.c_str(), 0777);
    std::string project = shared_directory(scans);
    ProjectText text_of(scans[0], project);
    std::vector<std::set<std::string>> names(scans.size());
    std::map<std::string, size_t> sources_with;
    for (size_t i = 0; i < scans.size(); i++) {
        names[i] =
            text_of.library_names(absolute(scans[i].cwd, scans[i].source));
        for (const std::string &name : names[i])
            sources_with[name]++;
    }
    size_t enough = std::min<size_t>(10, (scans.size() + 1) / 2);

    // where the compiles asked reach each header, in what they reach
    std::map<std::string, Asked> asked;
    for (const auto &[name, sources] : sources_with)
        if (sources >= enough)
            asked.emplace(name, Asked());
    std::vector<bool> taken(scans.size(), false);
    for (size_t i = 0; i < scans.size(); i++)
        if (!scans[i].known.empty()) {
            taken[i] = true;
            for (const std::string &name : names[i])
                if (auto found = asked.find(name); found != asked.end())
                    found->second.compiles++;
            note_reached(scans[i], scans[i].known, names[i], project, &asked);
        }
    // a round asks as many sources as there are jobs, each the one with the
    // most headers that too few compiles have been asked about
    size_t round = std::min(size_t(std::max(jobs, 1)), scans.size());
    for (;;) {
        std::vector<size_t> sources;
        while (sources.size() < round) {
            size_t best = scans.size(), most = 0;
            for (size_t i = 0; i < scans.size(); i++) {
                size_t open = 0;
                if (taken[i])
                    continue;
                for (const std::string &name : names[i]) {
                    auto found = asked.find(name);
                    open += found != asked.end() &&
                            found->second.compiles < kAskedPerHeader;
                }
                if (open > most) {
                    most = open;
                    best = i;
                }
            }
            if (best == scans.size())
                break;
            taken[best] = true;
            sources.push_back(best);
            for (const std::string &name : names[best])
                if (auto found = asked.find(name); found != asked.end())
                    found->second.compiles++;
        }
        if (sources.empty())
            break;
        std::vector<std::vector<std::string>> reached(sources.size());
        std::vector<std::thread> workers;
        for (size_t w = 0; w < sources.size(); w++)
            workers.emplace_back([&, w]() {
                reached_by_running(scans[sources[w]],
                                   directory + "/scan-" +
                                       std::to_string(getpid()) + "-" +
                                       std::to_string(w) + ".d",
                                   &reached[w]);
            });
        for (std::thread &worker : workers)
            worker.join();
        for (size_t w = 0; w < sources.size(); w++)
            note_reached(scans[sources[w]], reached[w], names[sources[w]],
                         project, &asked);
    }

    // those that ten sources have, or half of a smaller group, in the order
    // the sources reach them themselves: what a header declares only when
    // no earlier one has (glibc's pid_t, va_list) is then declared, in the
    // file, by the header that declares it in most of the compiles
    std::vector<std::pair<double, std::string>> chosen;
    for (const auto &[name, header] : asked)
        // (of the sources whose text has it, the part that the compiles
        // asked say: the others' lines are under a false condition)
        if (header.reached * 2 > header.compiles &&
            sources_with[name] * header.reached >= enough * header.compiles)
            chosen.emplace_back(header.place / double(header.reached), name);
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
