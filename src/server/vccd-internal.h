/*
 * vccd-internal.h: what the files of the server share: the request and worker
 * types, the state they keep between them (defined in the file named beside
 * each declaration) and the functions that cross a file.
 */
#ifndef VCCD_INTERNAL_H
#define VCCD_INTERNAL_H

/* functions one file defines and another calls: static when the server is
   compiled as one TU (VCC_UNITY, the default build), so they stay internal */
#ifndef VPRIV
#ifdef VCC_UNITY
#define VPRIV static
#else
#define VPRIV
#endif
#endif

#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <spawn.h>
#if defined(__GLIBC__) && !defined(__APPLE__)
#define posix_spawn_file_actions_addchdir posix_spawn_file_actions_addchdir_np
#endif
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef __APPLE__
#include <sys/event.h>
#else
#include <sys/epoll.h>
#include <sys/signalfd.h>
#endif
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include <poll.h>
#ifdef __APPLE__
#include <mach/mach.h>
#endif
#include "protocol.h"
#include "capabilities.h"
#include "driver/declaration-cache.h"
#include "frontend/pp/pp.h"
#include "frontend/lex/lex.h"
#include "common/intern.h"
#include "common/fail.h"
#include "frontend/pp/dircache.h"
#include "driver/driver.h"
#include "utils/fixdep.h"
#include "diagnostics-store.h"
#include "utils/ar.h"
#include "utils/shell.h"
#include "ld/ld.h"
#include "common/scoped-cleanup.h"
#include "port/task.h"

#define VCCD_STRINGS_MAX (VCCD_PROTOCOL_PAYLOAD_MAX / 2)
inline constexpr auto VCCD_QUEUE_SIZE = 4096;

namespace vccd
{

struct Request {
    char *raw; /* header + payload as received */
    size_t raw_length;
    int fds[3];
    const char *cwd;
    char **argv;
    char **envp;
    int argc;
    const char *tool; /* basename of argv[0] */
};

struct Worker {
    char *raw;
    char **strings;
};

/* compiles recurse (parser, emitter): vstack_guard_low() ends a TU that nests too
   deeply.  TSan keeps a fixed shadow call stack (64K frames) per thread and
   corrupts its state past it, so under TSan the guard must fire sooner. */
#if defined(__has_feature)
#if __has_feature(thread_sanitizer)
#define VCCD_WORKER_STACK_SIZE (2u << 20)
#endif
#endif
#ifndef VCCD_WORKER_STACK_SIZE
#define VCCD_WORKER_STACK_SIZE (16u << 20)
#endif

enum {
    VCCD_PROBE_NONE,
    VCCD_PROBE_CC,
    VCCD_PROBE_AS,
    VCCD_PROBE_SOURCE,
    VCCD_PROBE_LINK
};

/* shared state */
extern const char *backend_socket;
extern const char *linker_backend;
extern bool log_requests, own_preprocessor, own_compiler;
extern char self_executable[4096];
extern uint64_t self_build_id;
extern char tool_directory[4096];
extern int queue_fds[VCCD_QUEUE_SIZE];
extern unsigned queue_head, queue_tail;
extern pthread_mutex_t queue_lock;
extern _Atomic int active_count;
extern _Atomic unsigned long flush_count;
extern int restart_argc, listen_fd;
extern char **restart_argv;
extern const char *socket_path;
extern _Atomic int generation_restart_pending;
extern atomic_ulong probe_count, probe_compile_count, forward_count,
    spawn_count, preprocess_count, compile_count, failure_count, fallback_count,
    archive_count, link_count, host_count, objcopy_count, recipe_count,
    recipe_declined_count;

/* functions that cross a file */
VPRIV const char *request_input_find(const struct vccd::Request *r);
VPRIV bool request_is_compile(const struct vccd::Request *r);
VPRIV bool request_is_preprocess(const struct vccd::Request *r);
VPRIV bool request_is_version_banner(const struct vccd::Request *r);
/* cxx-prefix-worker.cpp: a C++ -c with -fcxx-prefix= compiled by a process
   that has the prefix analysed; -1: not such a job, or the worker could not
   (the caller compiles it itself) */
VPRIV int cxx_prefix_compile(int argc, char **argv,
                             const driver::Environment *env);
VPRIV bool option_takes_value(const char *a);
/* `vccd --cxx-prefix-worker`: the process itself; fd: its control socket */
VPRIV int cxx_prefix_worker_main(int fd);
VPRIV int compile_in_process(const struct vccd::Request *r, const char *src,
                             size_t len, bool final);
VPRIV int probe_cc_answer(const struct vccd::Request *r, int kind);
VPRIV int probe_kind_classify(const struct vccd::Request *r);
VPRIV int probe_stdin_compile(const struct vccd::Request *r, const char *src,
                              size_t n);
VPRIV int compile_delegate(const struct vccd::Request *r, const char *prog,
                           const char **kind);
VPRIV bool request_is_delegated_compile(const struct vccd::Request *r,
                                        const char *skip);
VPRIV void generation_restart(void);
VPRIV __attribute__((noreturn)) void server_drain_exit(int ls,
                                                       const char *sock);
VPRIV int compile_fixdep_after(const struct vccd::Request *r, int status);
VPRIV int backend_forward(const struct vccd::Request *r, const char *sock);
VPRIV int backend_forward_argv(const struct vccd::Request *r, int argc,
                               char **argv);
VPRIV int generation_enter(uint32_t pgrp);
VPRIV int generation_mismatch_enter(void);
VPRIV void generation_leave(void);
VPRIV int request_handle(const struct vccd::Request *r, const char **kind);
VPRIV int host_program_compile(const struct vccd::Request *r);
VPRIV bool request_is_host_link(const struct vccd::Request *r);
VPRIV int linker_run_in_process(const struct vccd::Request *r, int argc,
                                char **argv);
VPRIV bool probe_ld_is_query(const struct vccd::Request *r);
VPRIV int probe_ld_answer(const struct vccd::Request *r);
VPRIV int linker_run(const struct vccd::Request *r);
VPRIV void request_log(const struct vccd::Request *r, const char *kind,
                       int status, double t0);
VPRIV double clock_milliseconds(void);
VPRIV int objcopy_run(const struct vccd::Request *r, bool nm);
VPRIV void accept_park(void);
VPRIV void counters_print(void);
VPRIV int queue_pop(void);
VPRIV bool queue_push(int fd);
VPRIV int queue_pop_try(void);
VPRIV void worker_pool_job(void *arg);
VPRIV int fd_read_all(int fd, char **buf, size_t *len);
VPRIV bool fd_read_full(int fd, char *p, size_t n);
VPRIV bool request_receive(vccd::Worker *w, int conn, vccd::Request *r);
VPRIV const char *request_environment_get(const struct vccd::Request *r,
                                          const char *name);
VPRIV int recipe_run(const struct vccd::Request *r);
VPRIV void request_message_write(const struct vccd::Request *r, const char *fmt,
                                 const char *arg);
VPRIV int program_spawn(const struct vccd::Request *r, const char *prog);
VPRIV bool request_split(char *raw, char **strs, vccd::Request *r);
VPRIV void *worker_main(void *arg);
VPRIV bool fd_write_full(int fd, const char *p, size_t n);

} // namespace vccd
#endif
