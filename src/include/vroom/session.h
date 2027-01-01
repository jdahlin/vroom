/*
 * session.h: vroom as a library: compile, link and archive.
 *
 * Purpose: holds what jobs share, so that the second job is cheaper than the
 * first: found toolchains, files read, memory to use again.  A compiler command
 * makes one session and ends; vbuild keeps one for a build.
 * Boundary: services only.  Nothing in a session changes a job's result: what
 * does is in the job, or results could not be cached or repeated.  A session
 * has no directory of its own.  It reads no command line and no environment variable, prints nothing, and is not
 * passed down: each layer below gets the one service it needs.
 * Threads: compile, link and archive may be called from any thread, many at a
 * time.  All draw on port/task.h's one budget of CPU threads, which is the
 * process's: a second session has no more.  (ELF links will wait for each other
 * for as long as they go through ld_main, which holds a lock.)
 * Errors: a wrong input or a bug of ours that is caught is a status.  After
 * InternalError the job's own memory is dropped, but it left its work at an
 * unknown point: usable() says if what jobs share was touched.  A real crash
 * ends the process.
 */
#ifndef VCC_VROOM_SESSION_H
#define VCC_VROOM_SESSION_H

#include <stdint.h>
#include <string_view>

#include "common/hash-table.h"
#include "port/sync.h"
#include "vroom/header-boundary.h"
#include "vroom/kept.h"
#include "vroom/plan.h"
#include "vroom/result.h"
#include "vroom/stop.h"

namespace vroom
{

struct SessionOptions {
    /* The process ends when the session's one command has run.  A command with
       one source then peaks lower: what its headers took is given back before
       the analysis, and what is left goes with the process */
    bool one_command = false;
    /* CPU threads that one job may use, in the budget of port/task.h; 0: as it
       is best: one for a compile, the budget for an ELF link.  Changes no
       output */
    uint32_t job_threads = 0;
    /* What C sources include is analysed once and replayed for the next one.
       Their results then do not say which files were looked for and not found:
       not for who has to know what a result depends on */
    bool replays_headers = false;
    /* where toolchains are looked for, in place of this machine: for tests and
       for a system that is not installed.  A command's given files are its
       sources and change no toolchain */
    FileSource system;
    /* where the compiles stop, for a session of one command with one source;
       it outlives the session.  Null: nowhere */
    HeaderBoundary *boundary = nullptr;
    /* of one_command: its C++ sources share the analysis of vroom's own C++
       library, in processes of their own.  Changes no output */
    bool shares_library = false;
    bool is_sharing_told = false; /* ... and it is said which do not */
};

/* Called with each job's result, one call at a time, in the plan's order, on the
   thread that called Session::run.  The records are gone when that returns */
struct Reporter {
    void *context = nullptr;
    void (*compiled)(void *context, const CompileJob &job,
                     const CompileResult &result) = nullptr;
    void (*linked)(void *context, const LinkJob &job,
                   const LinkResult &result) = nullptr;
};

class Session
{
  public:
    explicit Session(const SessionOptions &given) : options(given)
    {
    }
    Session(const Session &) = delete;
    Session &operator=(const Session &) = delete;

    /* a command's toolchain found and its jobs planned; runs none of them.  For
       who has a scheduler, and keeps the answer while a job of it may run.  Commands
       for the same target and sysroot share a toolchain; it is looked for once */
    [[nodiscard]] Result<PreparedCommand> prepare(Invocation invocation);

    /* a command's jobs, its compiles at once and then its link.  For a front end
       with nothing of its own to schedule.  The first status not Ok */
    [[nodiscard]] Status run(const PreparedCommand &command,
                             const Reporter &reporter,
                             const StopFlag *stop = nullptr);

    /* the single jobs, for who has a scheduler (vbuild) */
    [[nodiscard]] CompileResult compile(const CompileJob &job,
                                        const StopFlag *stop = nullptr);
    /* `objects`: by the place of the input in the job; a File that has none is
       read from disk, and a CompiledInput must have one.  Objects that are not
       there yet: vroom/staged-link.h */
    [[nodiscard]] LinkResult link(const LinkJob &job,
                                  common::VspanRange<const LinkObject> objects,
                                  const StopFlag *stop = nullptr);
    [[nodiscard]] ArchiveResult archive(const ArchiveJob &job,
                                        const StopFlag *stop = nullptr);

    /* these files, or all under these directories, may have changed.  Between
       two such calls a session takes files to stand still */
    void files_changed(common::VspanRange<const std::string_view> paths);

    /* false: an internal error was in something that all jobs of the process
       share.  Jobs of any session then answer InternalError; only a new process
       helps */
    static bool usable();

  private:
    CompileResult compile_as(const CompileJob &job, const StopFlag *stop,
                             bool is_last);
    const Toolchain *toolchain_share(const Invocation &invocation,
                                     Status &status, Diagnostics &diagnostics);

    SessionOptions options;
    port::Mutex toolchain_mutex = PORT_MUTEX_INIT; /* of these two */
    /* all that were found: commands point to them, also to those that
       files_changed made old */
    Kept<Toolchain> toolchains;
    common::Owned<common::unordered_map<uint64_t, const Toolchain *>>
        toolchain_of; /* by toolchain_key; the current ones */
};

} // namespace vroom
#endif
