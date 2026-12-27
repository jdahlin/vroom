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

// The #include lines of a file that name one; *guarded: it is written to be
// read once
std::vector<Include> includes_in(const std::string &path, bool *guarded)
{
    std::vector<Include> found;
    int directives = 0;
    std::ifstream file(path);
    std::string line;
    while (std::getline(file, line)) {
        size_t at = line.find_first_not_of(" \t");
        if (at == std::string::npos || line[at] != '#')
            continue;
        at = line.find_first_not_of(" \t", at + 1);
        if (at == std::string::npos)
            continue;
        directives++;
        if ((directives == 1 && line.compare(at, 6, "ifndef") == 0) ||
            line.compare(at, 11, "pragma once") == 0)
            *guarded = true;
        if (line.compare(at, 7, "include") != 0)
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
                d.written = directory;
                d.path = absolute(compile.cwd, directory);
                d.quoted_only = option[2] == 'q';
                directories.push_back(d);
                break;
            }
    }

    // The headers `source` includes, itself or through the project's files: a
    // library's by its name in angle brackets, one of the project's by its
    // absolute path (those with an include guard: one read twice is meant to
    // be)
    std::set<std::string> headers_of(const std::string &source,
                                     const std::string &written)
    {
        std::set<std::string> names;
        std::set<const File *> seen;
        written_as.emplace(source, written);
        std::vector<const File *> open = {&read(source)};
        while (!open.empty()) {
            const File *file = open.back();
            open.pop_back();
            if (!seen.insert(file).second)
                continue;
            names.insert(file->library.begin(), file->library.end());
            for (const std::string &path : file->project) {
                const File &header = read(path);
                if (header.guarded && !include_line(path).empty())
                    names.insert(path);
                open.push_back(&header);
            }
        }
        return names;
    }

    // The line that includes headers_of's `name` by the path the sources
    // reach it by; empty when no line does (it is found only beside a file
    // whose path is relative)
    std::string include_line(const std::string &name)
    {
        if (name[0] != '/')
            return "#include <" + name + ">\n";
        const std::string &written = written_as[name];
        if (written[0] == '/')
            return "#include \"" + written + "\"\n";
        for (const Directory &d : directories) {
            std::string prefix = d.written + "/";
            if (d.quoted_only || written.compare(0, prefix.size(), prefix) != 0)
                continue;
            std::string rest = written.substr(prefix.size());
            for (const Directory &first : directories)
                if (!first.quoted_only && exists(first.path + "/" + rest)) {
                    if (&first == &d)
                        return "#include <" + rest + ">\n";
                    break;
                }
        }
        return std::string();
    }

    // Whether headers_of's `name`, and all it includes, has one path in the
    // sources read: a compile that reaches a file by another path than the
    // prefix has it by does not share
    bool has_one_path(const std::string &name)
    {
        std::set<std::string> seen;
        std::vector<std::string> open = {name};
        while (name[0] == '/' && !open.empty()) {
            std::string path = open.back();
            open.pop_back();
            if (!seen.insert(path).second)
                continue;
            if (several_paths.count(path))
                return false;
            const File &file = read(path);
            open.insert(open.end(), file.project.begin(), file.project.end());
        }
        return true;
    }

  private:
    struct Directory {
        std::string written, path; // as the command has it, and absolute
        bool quoted_only = false;
    };
    struct File {
        std::vector<std::string> library, project;
        std::vector<std::string> beside; // of project
        bool guarded = false;
    };

    const File &read(const std::string &path)
    {
        auto [found, added] = files.try_emplace(path);
        File &file = found->second;
        if (!added)
            return file;
        for (const Include &include : includes_in(path, &file.guarded)) {
            std::string to = project_file(include, path);
            if (!to.empty()) {
                file.project.push_back(to);
                if (!include.angled &&
                    exists(path.substr(0, path.rfind('/') + 1) +
                           include.name)) {
                    file.beside.push_back(to);
                    if (several_paths.count(path))
                        has_several_paths(to);
                }
            } else if (include.angled)
                file.library.push_back(include.name);
        }
        return file;
    }

    // The project's file an #include in `includer` names, or empty
    std::string project_file(const Include &include,
                             const std::string &includer)
    {
        if (project.empty())
            return std::string();
        std::string beside = includer.substr(0, includer.rfind('/') + 1);
        if (!include.angled && exists(beside + include.name)) {
            const std::string &from = written_as[includer];
            return within(beside + include.name,
                          from.substr(0, from.rfind('/') + 1) + include.name);
        }
        for (const Directory &d : directories) {
            if (include.angled && d.quoted_only)
                continue;
            if (exists(d.path + "/" + include.name))
                return within(d.path + "/" + include.name,
                              d.written + "/" + include.name);
        }
        return std::string();
    }

    std::string within(const std::string &path, const std::string &written)
    {
        std::string file = canonicalize_path(path);
        if (file.compare(0, project.size(), project) != 0)
            return std::string();
        if (auto [met, first] = written_as.emplace(file, written);
            !first && met->second != written)
            has_several_paths(file);
        return file;
    }

    // ... and so has what it includes from beside it
    void has_several_paths(const std::string &path)
    {
        if (!several_paths.insert(path).second)
            return;
        if (auto file = files.find(path); file != files.end())
            for (const std::string &beside : file->second.beside)
                has_several_paths(beside);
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
    // a project's file: the path the compiler has for it where it is first met
    std::map<std::string, std::string> written_as;
    // ... and those met by another path too
    std::set<std::string> several_paths;
    std::map<std::string, bool> known;
};

// A compile's words as the command that only lists what it reads, into
// `depfile`
std::vector<std::string> listing_command(const std::vector<std::string> &argv,
                                         const std::string &depfile)
{
    std::vector<std::string> words;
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

// What the compiles of the scans `asked` reach, by running them in one
// process, `jobs` at a time: it reads and lexes a header once for all of
// them.  Their files are named `under`-...  false: the process did not end
// well, and nothing is known
bool reached_by_running(const std::vector<PrefixScan> &scans,
                        const std::vector<size_t> &asked, int jobs,
                        const std::string &under,
                        std::vector<std::vector<std::string>> *reached)
{
    std::string list = under + ".list";
    std::ofstream file(list, std::ios::binary);
    for (size_t k = 0; k < asked.size(); k++) {
        std::vector<std::string> words = listing_command(
            scans[asked[k]].argv, under + "-" + std::to_string(k) + ".d");
        file << words.size() << '\0';
        for (const std::string &word : words)
            file << word << '\0';
    }
    file.close();
    std::string count = std::to_string(jobs);
    std::vector<std::string> words = {"vbuild", "--compile-each", list, count};
    std::vector<char *> argv;
    for (std::string &word : words)
        argv.push_back(word.data());
    argv.push_back(nullptr);
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    for (int fd = 0; fd < 3; fd++)
        posix_spawn_file_actions_addopen(&actions, fd, "/dev/null", O_RDWR, 0);
    // (the compiles of a group have one directory)
    const std::string &cwd = scans[asked[0]].cwd;
    if (!cwd.empty())
        posix_spawn_file_actions_addchdir_np(&actions, cwd.c_str());
    pid_t pid = 0;
    int status = 1;
    if (file && posix_spawn(&pid, "/proc/self/exe", &actions, nullptr,
                            argv.data(), environ) == 0) {
        while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
        }
    }
    posix_spawn_file_actions_destroy(&actions);
    unlink(list.c_str());
    // (one that fails names what it got to: a header not made yet)
    for (size_t k = 0; k < asked.size(); k++) {
        std::string depfile = under + "-" + std::to_string(k) + ".d";
        if (status == 0)
            read_depfile(depfile, &(*reached)[k]);
        unlink(depfile.c_str());
    }
    return status == 0;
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

// The file is dated a day back: a server takes no file that may be written
// after it began, which one written just before could be for all it can tell
bool write_prefix(const std::string &path, const std::string &text)
{
    // (another vbuild of the directory may have a server reading it)
    const std::string made = path + "." + std::to_string(getpid());
    std::ofstream file(made);
    file << text;
    file.close();
    struct timespec times[2];
    clock_gettime(CLOCK_REALTIME, &times[0]);
    times[0].tv_sec -= 24 * 60 * 60;
    times[1] = times[0];
    return file && utimensat(AT_FDCWD, made.c_str(), times, 0) == 0 &&
           rename(made.c_str(), path.c_str()) == 0;
}

// How many compiles are asked whether they reach a header that their text
// includes
const size_t kAskedPerHeader = 4;

struct Asked {
    size_t compiles = 0; // asked
    size_t reached = 0;  // ... and it was among what they reach
    double place = 0;    // where in that, summed (0: first)
};

// Those of `names` that the compile of `scan` reaches: the project's file, or
// a library's whose path ends in the name
void note_reached(const PrefixScan &scan,
                  const std::vector<std::string> &reached,
                  const std::set<std::string> &names,
                  const std::string &project,
                  std::map<std::string, Asked> *asked)
{
    std::vector<std::string> library;
    std::vector<size_t> at;
    std::map<std::string, size_t> own;
    for (size_t k = 0; k < reached.size(); k++) {
        std::string path = absolute(scan.cwd, reached[k]);
        if (!project.empty() && path.compare(0, project.size(), project) == 0) {
            own.emplace(path, k);
            continue;
        }
        library.push_back(path);
        at.push_back(k);
    }
    for (const std::string &name : names) {
        auto found = asked->find(name);
        if (found == asked->end())
            continue;
        if (auto k = own.find(name); k != own.end()) {
            found->second.reached++;
            found->second.place += double(k->second) / double(reached.size());
        }
        std::string tail = "/" + name;
        for (size_t k = 0; name[0] != '/' && k < library.size(); k++) {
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
                          const std::string &under, const std::string &group)
{
    // (a scan runs in its compile's directory)
    std::string directory = absolute(std::string(), under);
    mkdir(directory.c_str(), 0777);
    std::string project = shared_directory(scans);
    ProjectText text_of(scans[0], project);
    std::vector<std::set<std::string>> names(scans.size());
    std::map<std::string, size_t> sources_with;
    for (size_t i = 0; i < scans.size(); i++) {
        std::string source = absolute(scans[i].cwd, scans[i].source);
        std::string written = source;
        for (const std::string &word : scans[i].argv)
            if (absolute(scans[i].cwd, word) == source)
                written = word;
        names[i] = text_of.headers_of(source, written);
        for (const std::string &name : names[i])
            sources_with[name]++;
    }
    for (auto at = sources_with.begin(); at != sources_with.end();)
        if (text_of.has_one_path(at->first))
            ++at;
        else
            at = sources_with.erase(at);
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
    // the sources asked: each the one with the most headers that too few
    // compiles have been asked about
    std::vector<size_t> sources;
    for (;;) {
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
    std::vector<std::vector<std::string>> reached(sources.size());
    std::string scan = directory + "/scan-" + std::to_string(getpid());
    if (!sources.empty() &&
        !reached_by_running(scans, sources, std::max(jobs, 1), scan, &reached))
        // (one of them ended the process: each by itself, for the others)
        for (size_t k = 0; k < sources.size(); k++) {
            std::vector<std::vector<std::string>> one(1);
            if (reached_by_running(scans, {sources[k]}, 1, scan, &one))
                reached[k] = std::move(one[0]);
        }
    for (size_t k = 0; k < sources.size(); k++)
        note_reached(scans[sources[k]], reached[k], names[sources[k]], project,
                     &asked);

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
        text += text_of.include_line(name);
    char hash[32];
    std::snprintf(hash, sizeof hash, "%016zx",
                  std::hash<std::string>()(group + text));
    std::string path = directory + "/prefix-" + hash + ".h";
    if (!write_prefix(path, text))
        return std::string();
    return path;
}

bool drop_prefix_lines(const std::string &path, const LinesInError &lines)
{
    std::ifstream file(path);
    std::string text, one;
    bool dropped = false;
    for (int k = 1; std::getline(file, one); k++) {
        bool in_error = std::count(lines.line, lines.line + lines.count, k) > 0;
        if (in_error && !one.empty()) {
            one.clear();
            dropped = true;
        }
        text += one + "\n";
    }
    file.close();
    return dropped && write_prefix(path, text);
}

} // namespace vbuild
