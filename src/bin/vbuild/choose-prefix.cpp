// The file a group of compiles is given beyond their commands' own
// (boundary-server.cpp, "Added"; doc/PLAN-header-sharing.md HS5): the library
// headers that the group's sources include, each by the name most of them
// include it by, in the order they reach them.
//
// Which sources include a header is read off the text: the sources and the
// project's files they include (those under the directory the sources share,
// and those included in quotes, wherever they are), each read once, their
// conditions not evaluated.  That a compile really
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

// How often a file is written to be read.  Behind its guard: it has one, and
// directives after its end, so a compile that includes it again reads it again
// (Stockfish's types.h includes tune.h there)
enum class Reads { EachTime, Once, BehindGuard };

// Whether a file's text is anything but directives and comments, line by line
class CodeSeen
{
  public:
    void line(const std::string &text)
    {
        char first = 0; // that is no space and no comment's
        for (size_t i = 0; i < text.size() && !seen; i++) {
            if (in_comment) {
                in_comment = text.compare(i, 2, "*/") != 0;
                i += !in_comment;
            } else if (text.compare(i, 2, "/*") == 0) {
                in_comment = true;
                i++;
            } else if (text.compare(i, 2, "//") == 0) {
                break;
            } else if (std::strchr(" \t\r\f\v", text[i]) == nullptr) {
                if (first == 0)
                    first = text[i];
                seen = first != '#' && !in_directive;
                // (a comment does not begin in a string)
                if (text[i] == '"')
                    for (i++; i < text.size() && text[i] != '"'; i++)
                        i += text[i] == '\\';
            }
        }
        in_directive = (first == '#' || in_directive) && !text.empty() &&
                       text.back() == '\\';
    }
    bool seen = false;

  private:
    bool in_comment = false, in_directive = false;
};

// The #include lines of a file that name one
std::vector<Include> includes_in(const std::string &path, Reads *reads,
                                 bool *has_code)
{
    CodeSeen code;
    int depth = 0; // of #if, while the first directive's is open
    std::vector<Include> found;
    int directives = 0;
    std::ifstream file(path);
    std::string line;
    while (std::getline(file, line)) {
        code.line(line);
        size_t at = line.find_first_not_of(" \t");
        if (at == std::string::npos || line[at] != '#')
            continue;
        at = line.find_first_not_of(" \t", at + 1);
        if (at == std::string::npos)
            continue;
        directives++;
        if (line.compare(at, 11, "pragma once") == 0)
            *reads = Reads::Once;
        if (directives == 1 && line.compare(at, 6, "ifndef") == 0) {
            *reads = Reads::Once;
            depth = 1;
        } else if (depth > 0) {
            depth += line.compare(at, 2, "if") == 0;
            depth -= line.compare(at, 5, "endif") == 0;
            if (depth == 0)
                depth = -1;
        } else if (depth < 0) {
            *reads = Reads::BehindGuard;
        }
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
    *has_code = code.seen;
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
        for (size_t i = 0; i + 1 < argv.size(); i++)
            if (argv[i] == "-include")
                before.push_back(
                    {absolute(compile.cwd, argv[i + 1]), argv[i + 1]});
    }

    // The headers `source` includes, itself or through the project's files: a
    // library's by its name in angle brackets, one of the project's by its
    // absolute path (those with an include guard: one read twice is meant to
    // be).  In the order the compile meets them, its -include files first, as
    // the path it first has for a file is the one the file is read by
    std::set<std::string> headers_of(const std::string &source,
                                     const std::string &written)
    {
        std::set<std::string> names;
        std::set<const File *> seen;
        std::vector<Reached> open = {{source, written}};
        open.insert(open.end(), before.rbegin(), before.rend());
        while (!open.empty()) {
            const Reached at = std::move(open.back());
            open.pop_back();
            const File &file = read(at.path);
            if (!seen.insert(&file).second)
                continue;
            // (one of directives alone costs a compile next to nothing, and
            // what comes after it would be read with its macros)
            if (file.reads == Reads::Once && file.has_code &&
                at.path != source) {
                names.insert(at.path);
                written_as[at.path][at.written]++;
            }
            names.insert(file.library.begin(), file.library.end());
            open_included(at, file, &open);
        }
        return names;
    }

    // The path most sources reach a project's file by: a compile that has
    // another does not share what names its file (assert)
    std::string usual_path(const std::string &name) const
    {
        std::string written;
        size_t most = 0;
        if (auto found = written_as.find(name); found != written_as.end())
            for (const auto &[path, sources] : found->second)
                if (sources > most) {
                    most = sources;
                    written = path;
                }
        return written;
    }

    // The line that includes headers_of's `name` by that path; empty when no
    // line does (it is found only beside a file whose path is relative)
    std::string include_line(const std::string &name) const
    {
        if (name[0] != '/')
            return "#include <" + name + ">\n";
        const std::string written = usual_path(name);
        if (written[0] == '/')
            return "#include \"" + written + "\"\n";
        for (const Directory &d : directories) {
            std::string prefix = d.written + "/";
            if (d.quoted_only || written.compare(0, prefix.size(), prefix) != 0)
                continue;
            std::string rest = written.substr(prefix.size());
            for (const Directory &first : directories)
                if (!first.quoted_only && is_file(first.path + "/" + rest)) {
                    if (&first == &d)
                        return "#include <" + rest + ">\n";
                    break;
                }
        }
        return std::string();
    }

    // Adds the line for `name` to *lines, and before it one for each of `among`
    // that `name` would include by another path than the usual: a file is
    // read once, by the first
    void add_line(const std::string &name, const std::set<std::string> &among,
                  std::string *lines)
    {
        if (!added.insert(name).second)
            return;
        if (name[0] != '/') {
            *lines += include_line(name);
            return;
        }
        std::vector<Reached> open = {{name, usual_path(name)}};
        while (!open.empty()) {
            const Reached at = std::move(open.back());
            open.pop_back();
            if (passed.contains(at.path))
                continue;
            if (at.path != name && among.contains(at.path) &&
                !added.contains(at.path) && usual_path(at.path) != at.written)
                add_line(at.path, among, lines);
            if (!passed.insert(at.path).second)
                continue;
            const File &file = read(at.path);
            library_passed.insert(file.library.begin(), file.library.end());
            open_included(at, file, &open);
        }
        *lines += include_line(name);
    }

    // Whether a line of add_line's has the library's `name`, which is `path`,
    // and another would read it again: <cassert> defines the assert that the
    // project has since defined as its own
    bool is_repeated(const std::string &name, const std::string &path)
    {
        return library_passed.contains(name) &&
               read(path).reads == Reads::EachTime;
    }

    // Whether headers_of's `name` includes, itself or through another, a file
    // that a compile reads again: what the server had of it is then declared
    // twice, and the compile does not share
    bool is_read_again(const std::string &name)
    {
        std::set<std::string> seen;
        std::vector<std::string> open = {name};
        while (name[0] == '/' && !open.empty()) {
            std::string path = open.back();
            open.pop_back();
            if (!seen.insert(path).second)
                continue;
            const File &file = read(path);
            if (file.reads == Reads::BehindGuard)
                return true;
            for (const Named &to : file.project)
                open.push_back(to.path);
        }
        return false;
    }

  private:
    struct Directory {
        std::string written, path; // as the command has it, and absolute
        bool quoted_only = false;
    };
    // a file and the path the compiler has for it
    struct Reached {
        std::string path, written;
    };
    // what an #include names: as `written`, or that beside its includer
    struct Named {
        std::string path, written;
        bool beside = false;
    };
    struct File {
        std::vector<std::string> library;
        std::vector<Named> project;
        Reads reads = Reads::EachTime;
        bool has_code = false;
    };

    // what `file`, reached as `at`, includes, the first on top
    static void open_included(const Reached &at, const File &file,
                              std::vector<Reached> *open)
    {
        const std::string beside =
            at.written.substr(0, at.written.rfind('/') + 1);
        for (auto to = file.project.rbegin(); to != file.project.rend(); ++to) {
            if (to->beside)
                open->push_back({to->path, beside + to->written});
            else
                open->push_back({to->path, to->written});
        }
    }

    const File &read(const std::string &path)
    {
        auto [found, added] = files.try_emplace(path);
        File &file = found->second;
        if (!added)
            return file;
        for (const Include &include :
             includes_in(path, &file.reads, &file.has_code)) {
            Named to = project_file(include, path);
            if (!to.path.empty()) {
                file.project.push_back(std::move(to));
            } else if (include.angled)
                file.library.push_back(include.name);
        }
        return file;
    }

    // The project's file an #include in `includer` names, or none
    Named project_file(const Include &include, const std::string &includer)
    {
        if (include.name[0] == '/') {
            if (exists(include.name))
                return within(include, include.name, include.name);
            return {};
        }
        std::string beside = includer.substr(0, includer.rfind('/') + 1);
        if (!include.angled && exists(beside + include.name))
            return within(include, beside + include.name, include.name, true);
        for (const Directory &d : directories) {
            if (include.angled && d.quoted_only)
                continue;
            if (exists(d.path + "/" + include.name))
                return within(include, d.path + "/" + include.name,
                              d.written + "/" + include.name);
        }
        return {};
    }

    // ... which `path` is: under the sources' directory, or in quotes
    Named within(const Include &include, const std::string &path,
                 const std::string &written, bool beside = false) const
    {
        std::string file = canonicalize_path(path);
        if (include.angled &&
            (project.empty() || file.compare(0, project.size(), project) != 0))
            return {};
        return {file, written, beside};
    }

    bool exists(const std::string &path)
    {
        auto [found, added] = known.try_emplace(path, false);
        if (added)
            found->second = is_file(path);
        return found->second;
    }

    static bool is_file(const std::string &path)
    {
        struct stat st;
        return stat(path.c_str(), &st) == 0 && S_ISREG(st.st_mode);
    }

    std::string project; // its directory, "" for none
    std::vector<Directory> directories;
    std::vector<Reached> before; // the command's own -include files
    std::map<std::string, File> files;
    // a project's file: how many of the sources have it by which path
    std::map<std::string, std::map<std::string, size_t>> written_as;
    std::map<std::string, bool> known;
    // by add_line: the names it has lines for or is making, the project's
    // files those read, and the library's headers that these include
    std::set<std::string> added, passed, library_passed;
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
    std::string path;    // a library's: the file
    // where in what each compile reached: by the compile, in their order
    std::vector<std::pair<size_t, size_t>> places;
};

// How many of the compiles that reach both have `a` first, less those that
// have `b` first
int precedes(const Asked &a, const Asked &b)
{
    int more = 0;
    for (auto x = a.places.begin(), y = b.places.begin();
         x != a.places.end() && y != b.places.end();) {
        if (x->first == y->first) {
            more += x->second < y->second;
            more -= y->second < x->second;
        }
        const size_t compile = std::min(x->first, y->first);
        x += x->first == compile;
        y += y->first == compile;
    }
    return more;
}

// Those of `names` that the compile of `scan` reaches: the project's file, or
// a library's whose path ends in the name
void note_reached(const PrefixScan &scan, size_t compile,
                  const std::vector<std::string> &reached,
                  const std::set<std::string> &names,
                  std::map<std::string, Asked> *asked)
{
    std::vector<std::string> library;
    std::map<std::string, size_t> own;
    for (size_t k = 0; k < reached.size(); k++) {
        std::string path = absolute(scan.cwd, reached[k]);
        own.emplace(path, k);
        library.push_back(std::move(path));
    }
    for (const std::string &name : names) {
        auto found = asked->find(name);
        if (found == asked->end())
            continue;
        if (auto k = own.find(name); k != own.end()) {
            found->second.reached++;
            found->second.places.emplace_back(compile, k->second);
        }
        std::string tail = "/" + name;
        for (size_t k = 0; name[0] != '/' && k < library.size(); k++) {
            const std::string &path = library[k];
            if (path.size() <= tail.size() ||
                path.compare(path.size() - tail.size(), tail.size(), tail) != 0)
                continue;
            found->second.reached++;
            found->second.places.emplace_back(compile, k);
            found->second.path = path;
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
        if (text_of.is_read_again(at->first) ||
            text_of.include_line(at->first).empty())
            at = sources_with.erase(at);
        else
            ++at;
    size_t enough = std::min<size_t>(10, (scans.size() + 1) / 2);

    // where the compiles asked reach each header, in what they reach
    std::map<std::string, Asked> asked;
    for (const auto &[name, sources] : sources_with)
        if (sources >= enough)
            asked.emplace(name, Asked());
    std::vector<bool> taken(scans.size(), false);
    size_t compile = 0;
    for (size_t i = 0; i < scans.size(); i++)
        if (!scans[i].known.empty()) {
            taken[i] = true;
            for (const std::string &name : names[i])
                if (auto found = asked.find(name); found != asked.end())
                    found->second.compiles++;
            note_reached(scans[i], compile++, scans[i].known, names[i], &asked);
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
        note_reached(scans[sources[k]], compile++, reached[k],
                     names[sources[k]], &asked);

    // those that ten sources have, or half of a smaller group, in the order
    // most of the sources reach them themselves: what a header declares only
    // when no earlier one has (glibc's pid_t, va_list) is then declared, in
    // the file, by the header that declares it in most of the compiles, and
    // what a header looks up finds what it finds there
    std::vector<std::pair<int, std::string>> chosen;
    for (const auto &[name, header] : asked)
        // (of the sources whose text has it, the part that the compiles
        // asked say: the others' lines are under a false condition)
        if (header.reached * 2 > header.compiles &&
            sources_with[name] * header.reached >= enough * header.compiles)
            chosen.emplace_back(0, name);
    if (chosen.empty())
        return std::string();
    // (by how many of the others each comes before, less those it is after)
    for (auto &[order, name] : chosen)
        for (const auto &other : chosen) {
            const int more = precedes(asked[name], asked[other.second]);
            order += (more < 0) - (more > 0);
        }
    std::sort(chosen.begin(), chosen.end());
    std::set<std::string> among;
    for (const auto &[order, name] : chosen)
        among.insert(name);
    std::string text;
    for (const auto &[order, name] : chosen)
        if (name[0] == '/' || !text_of.is_repeated(name, asked[name].path))
            text_of.add_line(name, among, &text);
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
