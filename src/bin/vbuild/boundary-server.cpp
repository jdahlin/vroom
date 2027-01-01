// Compiles that share the analysis of their -include files
// (doc/PLAN-header-sharing.md, HS3).
//
// `vbuild --compile-server SECONDS COMPILER ARGS` runs one compile of a group as far
// as the boundary (vroom/header-boundary.h: the -include files are
// analysed, the main file is not entered) and stays there.  For each job
// vbuild sends it, it forks; the child takes the job's names and goes on
// into the compile.  The process has one thread, and vbuild, which has many,
// never forks: it starts the server as it starts any command.
//
// "Added" (HS4): the group's -include file is one vbuild gives the compile
// (an edge's vbuild_prefix), not the command's.  The compile to equal is
// then the command's, without the file, and a unit has of the file only
// what it includes itself.  The compiler tells what a child's unit reaches
// of the file's includes and what it depends on, and unit-watch.cpp holds
// the two together: a dependence on a file not reached by
// then, a file reached otherwise than a unit alone reaches it, or anything
// printed, and the child's result is not the compile's.
//
// A command that names an -include file of its own may be given more behind
// it.  To the compiler both are files the unit may not include, and the unit
// begins with the #include lines of the command's (own_include_lines): what
// the command has is then what the unit reaches, as for any other file.  A
// compile that misses there still has a server of the command's own file
// (SharedGroup::own).
//
// The other half is what vbuild does with a group (SharedCompiles): which
// compiles are one, starting and ending its server, a job sent and its
// result read.  A job whose child did not end as the compile alone would
// have ended is compiled alone, by the caller.
#include "unit-watch.h"
#include "vbuild.h"
#include "port/clock.h"
#include "port/file.h"

#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "../driver/process-line.h"
#include "../v++/program.h"
#include "command/make-quote.h"
#include "frontend/cplusplus/c/cc.h"
#include "frontend/cplusplus/owned.h"
#include "frontend/lex/lex.h"
#include "port/resources.h"
#include "vroom/header-boundary.h"

extern char **environ;

namespace vbuild
{

namespace
{

// What a child tells of its compile, after the server's 'F' (forked) and its
// own process number
struct ChildRecord {
    int32_t status;
    int32_t missed;
    int64_t cpu_ms;
    int64_t peak_rss_kb;
    // missed: the fact that says so, and its file or macro (the end of it)
    char why[96];
};

// A file the server read, as it was at the boundary
struct FileState {
    std::string path;
    dev_t device;
    ino_t inode;
    off_t size;
    struct timespec modified;
    // the inode's time, which no call sets: a generator that keeps the
    // file's own time writes this one
    struct timespec changed;
};

// a directory that paths without a file are in
struct AbsentFrom {
    std::string directory;
    bool is_directory = false;
    // the names were looked for when it had this time, and it has not
    // changed unseen since
    bool is_settled = false;
    struct timespec changed = {}; // as FileState's
    dev_t device = 0;
    ino_t inode = 0;
    std::vector<std::string> paths = {};
    // those of the paths that are symbolic links to nothing: a file made
    // where one leads to changes no time here
    std::vector<std::string> links = {};
};

struct Server {
    // when the compile began, by the clock file times are taken from
    struct timespec began;
    // what the compile printed before the boundary: each child prints it
    int printed = -1;
    std::vector<FileState> read;
    std::vector<AbsentFrom> absent;
    vroom::HeaderBoundary boundary;
    // in a child: where its record goes, and its job's names
    int record = -1;
    std::vector<std::string> names;
    std::string_view depfile_target; // of the names
    // added: the -include file is not the command's
    std::string added_file; // its path
    bool added = false;
    unsigned time_limit = 0; // shared_time_limit of the vbuild that started it
};

Server server;

// A child's record written, as the last thing it does
void tell_record(int status, const char *why = "", const char *what = "")
{
    struct rusage used;
    std::memset(&used, 0, sizeof used);
    getrusage(RUSAGE_SELF, &used);
    ChildRecord record = {
        .status = status,
        .missed = server.boundary.missed,
        .cpu_ms =
            (int64_t(used.ru_utime.tv_sec) + used.ru_stime.tv_sec) * 1000 +
            (used.ru_utime.tv_usec + used.ru_stime.tv_usec) / 1000,
        .peak_rss_kb = used.ru_maxrss,
        .why = {},
    };
    size_t length = std::strlen(what);
    if (length > 60)
        what += length - 60;
    std::snprintf(record.why, sizeof record.why, "%s %s", why, what);
    std::fflush(nullptr);
    const char *at = reinterpret_cast<const char *>(&record);
    size_t size = sizeof record;
    while (size) {
        ssize_t n = write(server.record, at, size);
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0)
            return;
        at += n;
        size -= size_t(n);
    }
}

// In a child: the unit is not what it is alone (unit-watch.h).  The child
// ends: what it wrote is removed by vbuild
void unit_missed(const char *why, const char *what)
{
    server.boundary.missed = true;
    tell_record(1, why, what);
    _exit(1);
}

bool state_of(const std::string &path, FileState *state)
{
    struct stat st;
    if (stat(path.c_str(), &st) != 0)
        return false;
    state->path = path;
    state->device = st.st_dev;
    state->inode = st.st_ino;
    state->size = st.st_size;
    state->modified = st.st_mtim;
    state->changed = st.st_ctim;
    return true;
}

bool before(const struct timespec &a, const struct timespec &b)
{
    if (a.tv_sec != b.tv_sec)
        return a.tv_sec < b.tv_sec;
    return a.tv_nsec < b.tv_nsec;
}

bool same_time(const struct timespec &a, const struct timespec &b)
{
    return a.tv_sec == b.tv_sec && a.tv_nsec == b.tv_nsec;
}

bool is_there(const std::string &path)
{
    struct stat st;
    return stat(path.c_str(), &st) == 0;
}

// Nothing was made at a path where the analysis found no file, or in a
// directory it found missing.  A name is looked for again only when its
// directory was written to since, or when it is a link
bool still_absent()
{
    for (AbsentFrom &from : server.absent) {
        struct stat st;
        bool is_directory = stat(from.directory.c_str(), &st) == 0;
        if (is_directory != from.is_directory)
            return false;
        if (!is_directory)
            continue;
        if (from.is_settled && st.st_dev == from.device &&
            st.st_ino == from.inode && same_time(st.st_ctim, from.changed)) {
            for (const std::string &path : from.links)
                if (is_there(path))
                    return false;
            continue;
        }
        struct timespec now;
        clock_gettime(CLOCK_REALTIME_COARSE, &now);
        from.changed = st.st_ctim;
        from.device = st.st_dev;
        from.inode = st.st_ino;
        from.links.clear();
        // (made in the tick of the clock that it is: another file may be)
        from.is_settled = before(st.st_ctim, now);
        for (const std::string &path : from.paths) {
            if (is_there(path))
                return false;
            if (lstat(path.c_str(), &st) == 0)
                from.links.push_back(path);
        }
    }
    return true;
}

void note_absent(const vroom::BoundaryStop &stop)
{
    std::unordered_map<std::string, size_t> of;
    std::unordered_set<std::string> known;
    for (const char *name : stop.absent) {
        std::string path = name;
        if (!known.insert(path).second)
            continue;
        size_t slash = path.rfind('/');
        std::string directory = ".";
        if (slash != std::string::npos)
            directory = path.substr(0, slash + 1);
        auto [found, is_new] = of.emplace(directory, server.absent.size());
        if (is_new)
            server.absent.push_back(
                {.directory = directory, .is_directory = is_there(directory)});
        server.absent[found->second].paths.push_back(path);
    }
}

// the files are those the boundary's analysis read
bool files_unchanged()
{
    for (const FileState &was : server.read) {
        FileState now;
        if (!state_of(was.path, &now) || now.device != was.device ||
            now.inode != was.inode || now.size != was.size ||
            !same_time(now.modified, was.modified) ||
            !same_time(now.changed, was.changed))
            return false;
    }
    return true;
}

int thread_count()
{
    std::ifstream status("/proc/self/status");
    std::string line;
    while (std::getline(status, line)) {
        if (line.rfind("Threads:", 0) == 0)
            return std::atoi(line.c_str() + 8);
    }
    return 0;
}

// A job: main file, output, depfile, depfile target and the #define and #undef
// lines of its macros (each ends in a NUL; an empty one is none), with the two
// descriptors its child writes to: its output, and its record
struct Request {
    std::vector<std::string> names;
    int output = -1;
    int record = -1;
};

constexpr size_t request_names = 5;
// the bytes of a request's names: a longer one is not sent
constexpr size_t request_bytes = 1 << 16;

// waits: for one; false when vbuild sends no more.  Otherwise false when none
// is there.  One that did not come whole ends the server, and so whatever
// waits for an answer: its descriptors may have come, or not
bool receive(Request *request, bool waits)
{
    static char text[request_bytes];
    union {
        char bytes[CMSG_SPACE(2 * sizeof(int))];
        struct cmsghdr align;
    } control;
    struct iovec io = {.iov_base = text, .iov_len = sizeof text};
    struct msghdr message = {};
    message.msg_iov = &io;
    message.msg_iovlen = 1;
    message.msg_control = control.bytes;
    message.msg_controllen = sizeof control.bytes;
    int flags = 0;
    if (!waits)
        flags = MSG_DONTWAIT;
    ssize_t n;
    do {
        n = recvmsg(0, &message, flags);
    } while (n < 0 && errno == EINTR);
    if (n == 0 || (n < 0 && errno == EAGAIN))
        return false;
    if (n < 0 || (message.msg_flags & (MSG_TRUNC | MSG_CTRUNC)))
        _exit(3);
    for (struct cmsghdr *c = CMSG_FIRSTHDR(&message); c;
         c = CMSG_NXTHDR(&message, c)) {
        if (c->cmsg_level != SOL_SOCKET || c->cmsg_type != SCM_RIGHTS ||
            c->cmsg_len != CMSG_LEN(2 * sizeof(int)))
            continue;
        int fds[2];
        std::memcpy(fds, CMSG_DATA(c), sizeof fds);
        request->output = fds[0];
        request->record = fds[1];
    }
    size_t at = 0;
    while (at < size_t(n) && request->names.size() < request_names) {
        size_t end = at;
        while (end < size_t(n) && text[end])
            end++;
        if (end == size_t(n))
            break;
        request->names.emplace_back(text + at, end - at);
        at = end + 1;
    }
    if (request->names.size() != request_names || request->output < 0)
        _exit(3);
    return true;
}

// The lines of the command's own -include files, and of the header that its
// -include-pch was made from: all but the added file's, which is the last
std::string own_include_lines(std::string_view all)
{
    size_t last = all.size() < 2 ? std::string_view::npos
                                 : all.rfind('\n', all.size() - 2);
    if (last == std::string_view::npos)
        return std::string();
    return std::string(all.substr(0, last + 1));
}

// A child, from the fork on: the job's output is its own, with what the
// compile printed so far
void become_job(Request &request, vroom::BoundaryStop &stop)
{
    signal(SIGCHLD, SIG_DFL);
    alarm(server.time_limit);
    int null = open("/dev/null", O_RDONLY);
    if (null >= 0) {
        dup2(null, 0);
        close(null);
    }
    dup2(request.output, 1);
    dup2(request.output, 2);
    close(request.output);
    char bytes[4096];
    off_t at = 0;
    for (;;) {
        ssize_t n = pread(server.printed, bytes, sizeof bytes, at);
        if (n <= 0)
            break;
        (void)port::file_write_all(1, bytes, size_t(n));
        at += n;
    }
    close(server.printed);
    // (freeing what the server made would first copy its pages)
    cplusplus::process_ends_after_job = true;
    port::process_shares_job = true;
    server.record = request.record;
    const pid_t self = getpid();
    (void)port::file_write_all(
        server.record, reinterpret_cast<const char *>(&self), sizeof self);
    server.names = std::move(request.names);
    server.depfile_target = server.names[3];
    server.boundary.names = {.source = server.names[0],
                             .output = server.names[1],
                             .depfile = server.names[2],
                             .depfile_targets = {&server.depfile_target,
                                                 &server.depfile_target + 1}};
    if (server.added)
        server.names[4] += own_include_lines(stop.includes);
    if (!server.names[4].empty())
        stop.definitions = server.names[4].c_str();
}

// The line of the added file that a message comes from: its own, or that of
// the #include that leads to it; 0 when it is none
int line_of_added(const vroom::Diagnostic &message)
{
    if (message.location.path == server.added_file)
        return int(message.location.line);
    for (const vroom::SourceLocation &from : message.included_from)
        if (from.path == server.added_file)
            return int(from.line);
    return 0;
}

// The added file does not compile: vbuild is told the lines of it that the
// errors come from (choose-prefix.cpp, drop_prefix_lines).  A warning too: a
// compile without the file may not print it
void tell_lines_in_error(const vroom::Diagnostics &messages)
{
    LinesInError lines;
    for (const vroom::Diagnostic &message : messages.all()) {
        if (message.severity < vroom::Severity::Warning ||
            lines.count == std::size(lines.line))
            continue;
        const int line = line_of_added(message);
        if (line && (lines.count == 0 || lines.line[lines.count - 1] != line))
            lines.line[lines.count++] = line;
    }
    if (lines.count > 0)
        (void)!send(0, &lines, sizeof lines, MSG_NOSIGNAL);
}

// vroom::HeaderBoundary::reached.  In the server it returns never; in a
// child, once, with the job's names
void at_boundary(void *, vroom::HeaderBoundary &boundary,
                 vroom::BoundaryStop &stop)
{
    if (stop.has_ended) {
        tell_lines_in_error(stop.diagnostics);
        _exit(3);
    }
    // (a thread would not be in the child: the compile has none here, and
    // this keeps it so)
    if (boundary.missed || thread_count() != 1)
        _exit(3);
    // (what an added file's compile printed, a compile without it does not
    // print: a warning in a file the unit may not include)
    if (server.added && (!stop.diagnostics.all().empty() ||
                         lseek(server.printed, 0, SEEK_END) != 0)) {
        tell_lines_in_error(stop.diagnostics);
        _exit(3);
    }
    for (const char *name : stop.read) {
        FileState state;
        // written since the compile began: which of its texts was read is
        // not known
        if (!state_of(name, &state) || !before(state.modified, server.began) ||
            !before(state.changed, server.began))
            _exit(3);
        server.read.push_back(state);
    }
    // (none read: not told, and nothing would be seen to change)
    if (stop.read.empty())
        _exit(3);
    note_absent(stop);
    alarm(0);
    std::fflush(nullptr);
    // (what each child would do again, and copy pages for)
    cc::tables_ready();
    struct sigaction reap = {};
    reap.sa_handler = SIG_IGN;
    reap.sa_flags = SA_NOCLDWAIT;
    sigaction(SIGCHLD, &reap, nullptr);
    for (;;) {
        // (the files are looked at after the requests came, so once for all
        // that wait: a thousand calls, as long as a fork)
        std::vector<Request> waiting(1);
        if (!receive(&waiting.back(), true))
            _exit(0);
        for (Request next; receive(&next, false); next = {})
            waiting.push_back(std::move(next));
        if (!files_unchanged() || !still_absent())
            _exit(0);
        for (size_t i = 0; i < waiting.size(); i++) {
            Request &request = waiting[i];
            (void)port::file_write_all(request.record, "F", 1);
            pid_t child = fork();
            if (child == 0) {
                // (another job's output ends when all that write to it have)
                for (size_t j = i + 1; j < waiting.size(); j++) {
                    close(waiting[j].output);
                    close(waiting[j].record);
                }
                become_job(request, stop);
                return;
            }
            close(request.output);
            close(request.record);
        }
    }
}

} // namespace

// argv: vbuild --compile-server SECONDS COMPILER ARGS; the requests come on
// descriptor 0
int compile_server(int argc, char **argv)
{
    port::stack_limit_raise(compile_stack);
    server.boundary.reached = at_boundary;
    // --compile-server SECONDS COMPILER ARGS
    // --compile-server-added SECONDS FILE COMPILER ARGS
    // --compile-server-imports SECONDS LINES COMPILER ARGS
    server.time_limit = static_cast<unsigned>(std::atoi(argv[2]));
    signal(SIGALRM, SIG_DFL);
    alarm(server.time_limit);
    int first = 3;
    std::string added;
    if (std::strcmp(argv[1], "--compile-server-added") == 0 && argc > 4) {
        added = argv[3];
        server.added_file = added;
        first = 4;
        server.added = true;
        server.boundary.watch = unit_watch(unit_missed);
    }
    if (std::strcmp(argv[1], "--compile-server-imports") == 0 && argc > 4) {
        server.boundary.first_lines = argv[3];
        first = 4;
    }
    std::vector<std::string> args;
    if (!expand_response_files(
            std::vector<std::string>(argv + first, argv + argc), &args))
        return 1;
    if (server.added) {
        args.push_back("-include");
        args.push_back(added);
    }
    std::vector<char *> a;
    for (std::string &s : args)
        a.push_back(s.data());
    a.push_back(nullptr);
    server.printed = memfd_create("vbuild-printed", MFD_CLOEXEC);
    if (server.printed < 0)
        return 1;
    dup2(server.printed, 1);
    dup2(server.printed, 2);
    // (nor in a child: most files it includes are read here)
    lex::file_prefetch_set(false);
    clock_gettime(CLOCK_REALTIME_COARSE, &server.began);
    // A freshly chosen prefix can still be in this clock tick. Wait at
    // most one tick before reading it, keeping the strict ctime check
    // for every input (including this one) at the boundary.
    if (server.added) {
        struct stat st{};
        struct timespec tick{};
        if (stat(added.c_str(), &st) == 0 &&
            !before(st.st_ctim, server.began) &&
            clock_getres(CLOCK_REALTIME_COARSE, &tick) == 0) {
            nanosleep(&tick, nullptr);
            clock_gettime(CLOCK_REALTIME_COARSE, &server.began);
        }
    }
    driver::ProcessLine process;
    driver::process_line_read(int(args.size()), a.data(), process);
    int status = vxx::program_run(process.line, {.boundary = &server.boundary});
    // (a compile that did not get to the boundary, or is not one that has
    // one: nothing to share)
    if (server.record < 0)
        return 1;
    tell_record(status);
    // (not exit: freeing what the server made would first copy its pages)
    _exit(status);
}

// ---- vbuild's side ---------------------------------------------------------

// `word`, a -D option, defines a macro whose definition may be left to a
// line run before the main file: an object-like one of a name that is no
// compiler's or library's, and of one line
bool define_of(const std::string &word, std::string *name, std::string *value)
{
    size_t end = word.find('=');
    *value = "1";
    if (end == std::string::npos)
        end = word.size();
    else
        *value = word.substr(end + 1);
    *name = word.substr(2, end - 2);
    if (name->empty() || *name == "defined" || *name == "unix" ||
        *name == "linux" || (*name)[0] == '_' ||
        std::isdigit(static_cast<unsigned char>((*name)[0])))
        return false;
    for (unsigned char c : *name)
        if (!std::isalnum(c) && c != '_')
            return false;
    return value->find_first_of("\n\r\\") == std::string::npos;
}

// The -D options that compiles of a group may differ in, taken out of the
// key: a unit has of an added file what it has when it defines such a macro
// itself before it includes it, which the compiler tells
// (PrefixFact::MacroUsed, ReachedAfterMacros).  None when an option reads
// macros or their order: -U, a name defined twice (a warning), -imacros
void defines_from(const std::vector<std::string> &argv, SharedJob *job)
{
    std::string name, value;
    for (const std::string &word : argv) {
        if (word.rfind("-U", 0) == 0 || word.rfind("-imacros", 0) == 0 ||
            word.rfind("-Wp,", 0) == 0 || word == "-D" ||
            word == "-Xpreprocessor" || word == "-Xclang") {
            job->defines.clear();
            return;
        }
        if (word.rfind("-D", 0) == 0 && define_of(word, &name, &value) &&
            !job->defines.emplace(name, value).second) {
            job->defines.clear();
            return;
        }
    }
}

// The lines that make the macros of `from` those of `to`
std::string definitions_between(const std::map<std::string, std::string> &from,
                                const std::map<std::string, std::string> &to)
{
    std::string lines;
    for (const auto &[name, value] : from) {
        auto kept = to.find(name);
        if (kept == to.end() || kept->second != value)
            lines += "#undef " + name + "\n";
    }
    for (const auto &[name, value] : to) {
        auto had = from.find(name);
        if (had == from.end() || had->second != value)
            lines += "#define " + name + " " + value + "\n";
    }
    return lines;
}

// The compile's names in its argv, and the argv without them: equal keys are
// compiles that differ in those names alone.  False when the compile is not
// one to share: no -include, a name given in a way this does not read, or
// one the driver would make from another.
bool shared_compile_key(const std::vector<std::string> &argv,
                        const std::string &cwd,
                        const std::vector<std::string> &sources,
                        const std::string &prefix, std::string *key,
                        SharedJob *job, const std::string &imports)
{
    *key = cwd;
    bool depends = false, debug = false, macros_alone = false;
    bool includes = false;
    for (const std::string &word : argv) {
        debug = debug || (word.rfind("-g", 0) == 0 && word != "-g0");
        macros_alone = macros_alone || word.rfind("-imacros", 0) == 0;
        includes = includes || word == "-include" || word == "-include-pch";
    }
    // (-g: the line table's list has the files in the order they are read)
    if (!imports.empty()) {
        if (includes || debug)
            return false;
        includes = true;
        *key += std::string(1, '\0') + "<imports>" + imports;
    }
    // (-g: the files an added one reads are in the line table's list;
    // -imacros is read before the -include files, not after)
    job->added = imports.empty() && !prefix.empty() && !debug &&
                 !(includes && macros_alone);
    if (job->added && !includes)
        defines_from(argv, job);
    job->own_includes = job->added && includes;
    size_t mains = 0;
    std::string defined, value;
    vroom::Storage quoted;
    std::string target;
    for (size_t i = 0; i < argv.size(); i++) {
        const std::string &word = argv[i];
        if (!word.empty() && word[0] == '@')
            return false;
        std::string *name = nullptr;
        if (word == "-o")
            name = &job->output;
        else if (word == "-MF")
            name = &job->depfile;
        if (name) {
            if (i + 1 >= argv.size() || !name->empty())
                return false;
            *name = argv[++i];
            *key += '\0' + word;
            continue;
        }
        if (word == "-MT" || word == "-MQ") {
            if (i + 1 >= argv.size())
                return false;
            const std::string &name = argv[++i];
            if (!target.empty())
                target += ' ';
            target += word == "-MQ" ? command::make_quote(quoted, name)
                                    : std::string_view(name);
            *key += '\0' + word;
            continue;
        }
        // (a name for the depfile, or its target, may be in these)
        if (word == "-Xpreprocessor" || word.rfind("-Wp,-M", 0) == 0)
            return false;
        if (word.rfind("-D", 0) == 0 && define_of(word, &defined, &value) &&
            job->defines.contains(defined))
            continue;
        depends = depends || word == "-MD" || word == "-MMD";
        bool main = false;
        for (const std::string &source : sources)
            main = main || word == source || canonicalize_path(word) == source;
        if (main) {
            mains++;
            job->main_file = word;
            // (its suffix says the language)
            *key += std::string(1, '\0') + "<main>";
            if (size_t dot = word.rfind('.'); dot != std::string::npos)
                *key += word.substr(dot);
            continue;
        }
        *key += '\0' + word;
    }
    if (job->added)
        *key += std::string(1, '\0') + "<added>" + prefix;
    if ((!includes && !job->added) || mains != 1 || job->output.empty())
        return false;
    // (the driver names a depfile after the output, before the boundary)
    if (depends && job->depfile.empty())
        return false;
    job->depfile_target = target;
    // -MT's default: the output
    if (job->depfile_target.empty())
        job->depfile_target = command::make_quote(quoted, job->output);
    return true;
}

std::string added_prefix(const Edge *edge)
{
    std::string named = edge->get("vbuild_prefix");
    if (named.empty())
        return edge->prefix;
    char *real = realpath(named.c_str(), nullptr);
    if (!real)
        return std::string();
    std::string path = real;
    std::free(real);
    return path;
}

SharedGroup::~SharedGroup()
{
    end();
}

// (mu held, or no job left) The server is ended, and waited for: it waits
// for a job, or analyses what no job asks for any more.  Killed: one that is
// stopped would not end by itself
void SharedGroup::end()
{
    if (requests >= 0) {
        close(requests);
        requests = -1;
    }
    if (process <= 0)
        return;
    kill(process, SIGKILL);
    int status = 0;
    struct rusage ru;
    std::memset(&ru, 0, sizeof ru);
    while (wait4(process, &status, 0, &ru) < 0 && errno == EINTR) {
    }
    process = 0;
    servers++;
    if (ru.ru_maxrss > server_peak_rss_kb)
        server_peak_rss_kb = ru.ru_maxrss;
    server_cpu_ms += (int64_t(ru.ru_utime.tv_sec) + ru.ru_stime.tv_sec) * 1000 +
                     (ru.ru_utime.tv_usec + ru.ru_stime.tv_usec) / 1000;
}

bool SharedGroup::start(const std::string &cwd)
{
    int ends[2];
    if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, ends) != 0)
        return false;
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_adddup2(&fa, ends[1], 0);
    posix_spawn_file_actions_addopen(&fa, 1, "/dev/null", O_WRONLY, 0);
    posix_spawn_file_actions_addopen(&fa, 2, "/dev/null", O_WRONLY, 0);
    if (!cwd.empty())
        posix_spawn_file_actions_addchdir_np(&fa, cwd.c_str());
    std::vector<std::string> words = argv;
    const std::string limit = std::to_string(shared_time_limit);
    if (!imports.empty())
        words.insert(words.begin(),
                     {"vbuild", "--compile-server-imports", limit, imports});
    else if (added.empty())
        words.insert(words.begin(), {"vbuild", "--compile-server", limit});
    else
        words.insert(words.begin(),
                     {"vbuild", "--compile-server-added", limit, added});
    std::vector<char *> a;
    for (std::string &w : words)
        a.push_back(w.data());
    a.push_back(nullptr);
    pid_t pid = 0;
    int e =
        posix_spawn(&pid, "/proc/self/exe", &fa, nullptr, a.data(), environ);
    posix_spawn_file_actions_destroy(&fa);
    close(ends[1]);
    if (e != 0) {
        close(ends[0]);
        return false;
    }
    requests = ends[0];
    process = pid;
    return true;
}

int64_t monotonic_ms()
{
    return int64_t(port::clock_seconds() * 1000);
}

// `fd` has something to read, or its other end is closed, before the clock
// is at `until` (0: no limit).  A process ends itself after shared_time_limit
// (compile_server, become_job), but not one that is stopped
bool answers(int fd, int64_t until)
{
    for (;;) {
        int wait = -1;
        if (until)
            wait = int(std::clamp<int64_t>(until - monotonic_ms(), 0, 1 << 30));
        struct pollfd asked = {.fd = fd, .events = POLLIN, .revents = 0};
        int n = poll(&asked, 1, wait);
        if (n > 0)
            return true;
        if (n == 0 && monotonic_ms() >= until)
            return false;
        if (n < 0 && errno != EINTR)
            return true;
    }
}

// when a process asked something now is taken for stopped: it would have
// ended itself 2 seconds before
int64_t answer_until()
{
    if (!shared_time_limit)
        return 0;
    return monotonic_ms() + (int64_t(shared_time_limit) + 2) * 1000;
}

// The job's compile as a child of the group's server.  The answer says
// whether the child's result is the compile's (Shared: r has it); otherwise
// why not, and the caller compiles the job alone.
SharedResult SharedGroup::compile(const std::string &cwd, const SharedJob &job,
                                  Finished *r)
{
    // (as often as a header is dropped: each has a line of the file)
    for (;;) {
        int before;
        {
            std::lock_guard<std::mutex> lock(mu);
            before = dropped;
        }
        SharedResult result = ask(cwd, job, r);
        std::lock_guard<std::mutex> lock(mu);
        if (result != SharedResult::NoServer || dropped == before)
            return result;
    }
}

// compile, by the server there is or one started
SharedResult SharedGroup::ask(const std::string &cwd, const SharedJob &job,
                              Finished *r)
{
    int output[2] = {-1, -1}, record[2] = {-1, -1};
    pid_t served = 0;
    {
        std::lock_guard<std::mutex> lock(mu);
        if (disabled)
            return SharedResult::NoServer;
        std::string text;
        const std::string definitions =
            definitions_between(defines, job.defines);
        for (const std::string *name :
             {&job.main_file, &job.output, &job.depfile, &job.depfile_target,
              &definitions}) {
            text += *name;
            text += '\0';
        }
        if (text.size() > request_bytes)
            return SharedResult::NoServer;
        if (requests < 0 && !start(cwd)) {
            disabled = true;
            return SharedResult::NoServer;
        }
        if (pipe2(output, O_CLOEXEC) != 0)
            return SharedResult::NoServer;
        if (pipe2(record, O_CLOEXEC) != 0) {
            close(output[0]);
            close(output[1]);
            return SharedResult::NoServer;
        }
        union {
            char bytes[CMSG_SPACE(2 * sizeof(int))];
            struct cmsghdr align;
        } control;
        std::memset(&control, 0, sizeof control);
        struct iovec io = {.iov_base = text.data(), .iov_len = text.size()};
        struct msghdr message = {};
        message.msg_iov = &io;
        message.msg_iovlen = 1;
        message.msg_control = control.bytes;
        message.msg_controllen = sizeof control.bytes;
        struct cmsghdr *c = CMSG_FIRSTHDR(&message);
        c->cmsg_level = SOL_SOCKET;
        c->cmsg_type = SCM_RIGHTS;
        c->cmsg_len = CMSG_LEN(2 * sizeof(int));
        int fds[2] = {output[1], record[1]};
        std::memcpy(CMSG_DATA(c), fds, sizeof fds);
        ssize_t sent;
        do {
            sent = sendmsg(requests, &message, MSG_NOSIGNAL);
        } while (sent < 0 && errno == EINTR);
        close(output[1]);
        close(record[1]);
        served = process;
        if (sent < 0) {
            close(output[0]);
            close(record[0]);
            gone(served);
            return SharedResult::NoServer;
        }
    }
    // (first that there is a child, which the server says before it forks:
    // others may find the server gone while this one runs)
    char answer[1 + sizeof(ChildRecord)];
    ssize_t begins = 0;
    if (answers(record[0], answer_until())) {
        do {
            begins = read(record[0], answer, 1);
        } while (begins < 0 && errno == EINTR);
    }
    size_t have = size_t(std::max<ssize_t>(begins, 0));
    if (have) {
        std::lock_guard<std::mutex> lock(mu);
        if (process == served)
            forked++;
    }
    // (then its process, which the child says first)
    pid_t child_process = 0;
    const int64_t until = answer_until();
    bool stopped = false;
    if (have && answers(record[0], until)) {
        ssize_t n;
        do {
            n = read(record[0], &child_process, sizeof child_process);
        } while (n < 0 && errno == EINTR);
        if (n != sizeof child_process)
            child_process = 0;
    }
    char buf[65536];
    while (have) {
        if (!answers(output[0], until)) {
            stopped = true;
            break;
        }
        ssize_t n = read(output[0], buf, sizeof buf);
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0)
            break;
        r->output.append(buf, size_t(n));
    }
    close(output[0]);
    while (have && !stopped && have < sizeof answer) {
        if (!answers(record[0], until)) {
            stopped = true;
            break;
        }
        ssize_t n = read(record[0], answer + have, sizeof answer - have);
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0)
            break;
        have += size_t(n);
    }
    // (it has not closed its end: the process is still that child)
    if (stopped && child_process > 0)
        kill(child_process, SIGKILL);
    close(record[0]);
    if (have == 0) {
        // the server ended before this job: its -include files do not
        // compile to a boundary, or they changed; or it is stopped
        std::lock_guard<std::mutex> lock(mu);
        gone(served);
        r->output.clear();
        return SharedResult::NoServer;
    }
    ChildRecord child = {.status = 1};
    if (have == sizeof answer)
        std::memcpy(&child, answer + 1, sizeof child);
    // (added: a compile without the file prints its warnings with the
    // includes that lead to them, which a child does not know)
    if (!added.empty() && child.status == 0 && !r->output.empty()) {
        child.missed = 1;
        std::snprintf(child.why, sizeof child.why, "printed");
    }
    child.why[sizeof child.why - 1] = 0;
    r->why = child.why;
    // (failed: its first error)
    if (!child.missed && child.status != 0) {
        size_t error = r->output.find("error:");
        size_t line = 0;
        if (error != std::string::npos)
            line = r->output.rfind('\n', error) + 1;
        r->why = r->output.substr(line, r->output.find('\n', line) - line);
        // (it did not say: killed, or it took longer than shared_time_limit)
        if (have != sizeof answer && error == std::string::npos)
            r->why = "ended";
    }
    if (child.missed || child.status != 0) {
        r->tried_cpu_ms += child.cpu_ms;
        // nothing of the child's is the compile's: what it printed, and
        // what it may have written
        r->output.clear();
        for (const std::string *name : {&job.output, &job.depfile}) {
            if (name->empty())
                continue;
            std::string path = *name;
            if (path[0] != '/' && !cwd.empty())
                path = cwd + "/" + path;
            // (not /dev/null)
            struct stat st;
            if (lstat(path.c_str(), &st) == 0 && S_ISREG(st.st_mode))
                unlink(path.c_str());
        }
        if (child.missed)
            return SharedResult::Missed;
        return SharedResult::Failed;
    }
    r->status = 0;
    r->cpu_ms = child.cpu_ms;
    r->peak_rss_kb = child.peak_rss_kb;
    return SharedResult::Shared;
}

// (mu held) The server ended by itself.  One that never forked has nothing
// to share, and no other is started for the group, unless the file is one
// vbuild chose, which is tried without the headers that do not compile
// there; after one that did, the next job starts another
void SharedGroup::gone(pid_t served)
{
    if (process != served)
        return;
    LinesInError lines;
    ssize_t got = recv(requests, &lines, sizeof lines, MSG_DONTWAIT);
    // (told once, before what is queued: it left a request unread)
    if (got < 0 && errno == ECONNRESET)
        got = recv(requests, &lines, sizeof lines, MSG_DONTWAIT);
    bool again = chosen && forked == 0 && got == sizeof lines &&
                 drop_prefix_lines(added, lines);
    if (again)
        dropped++;
    end();
    if (forked == 0 && !again)
        disabled = true;
    forked = 0;
}

const char *shared_result_name(SharedResult result)
{
    switch (result) {
    case SharedResult::Alone:
        return "-";
    case SharedResult::Shared:
        return "shared";
    case SharedResult::Missed:
        return "missed";
    case SharedResult::Failed:
        return "failed";
    case SharedResult::NoServer:
        return "no-server";
    }
    return "-";
}

} // namespace vbuild
