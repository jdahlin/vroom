/*
 * output.c: everything a job writes: files, the per-thread object state, and the object itself.
 *
 * Files are written to a temporary next to the target and renamed over it, so an interrupted or failed
 * job leaves the old file or none, never a torn one (a device or fifo is written in place).  A new
 * file gets the client's umask (driver_client_umask, set by the vccd dispatcher) and a job whose client has
 * gone (driver_client_connection closed) writes nothing.  The object state (assembler, ElfObj, 4 GB reserved output
 * buffer) is expensive to build, so a thread takes one from a locked free list at the start of a -c
 * job (driver_object_state_acquire) and returns it at the end (driver_object_state_release); driver_assembler, driver_object and driver_object_buffer are valid in
 * between only.  driver_object_write lays out the object (ELF, or Mach-O for Darwin targets) and writes it
 * with one write.  Failures are reported on the job's error fd and returned as 1.
 */
#include "port/memory.h"
#include "port/fd.h"
#include "port/sync.h"
#include <array>
#include "driver-internal.h"
#include "port/reserve.h"

namespace driver
{

/* path relative to cwd (if set) */
VPRIV const char *path_resolve(const char *cwd, const char *path, char *buf,
                               size_t cap)
{
    if (!cwd || path[0] == '/')
        return path;
    snprintf(buf, cap, "%s/%s", cwd, path);
    return buf;
}

VPRIV int output_write_all(int fd, const char *p, size_t n)
{
    port::vaddress_touch(p, n);
    while (n) {
        ptrdiff_t w = port::fd_write(fd, p, n);

        if (w < 0 && errno == EINTR)
            continue;
        if (w <= 0)
            return -1;
        p += w;
        n -= static_cast<size_t>(w);
    }
    return 0;
}

/* outputs go to a temporary next to the target, renamed over it when complete:
   an interrupted or failed job leaves the old file or none, never a torn one */
thread_local int client_umask = -1;
thread_local int client_connection = -1;

/* the client closed its end (it was killed, or make was interrupted): the
 * request is all it sends, so anything readable now is the EOF */
VPRIV bool client_is_gone()
{
    pollfd pf = {
        .fd = driver::client_connection, .events = POLLIN, .revents = 0};
    char c;

    return driver::client_connection >= 0 && poll(&pf, 1, 0) == 1 &&
           recv(driver::client_connection, &c, 1, MSG_PEEK | MSG_DONTWAIT) == 0;
}

/* a new output's mode: the client's umask under vccd */
VPRIV void output_mode_set(int fd)
{
    if (driver::client_umask >= 0)
        fchmod(fd, 0666 & ~static_cast<mode_t>(driver::client_umask));
}

VPRIV bool output_temporary_name(char *t, size_t cap, const char *f)
{
    static std::atomic<unsigned> seq;
    port::FileStat st;

    /* /dev/null, a fifo, ...: written where it is, a rename would replace it */
    if (!port::path_stat(f, &st) && !port::mode_is_regular(st.st_mode)) {
        snprintf(t, cap, "%s", f);
        return false;
    }
    snprintf(t, cap, "%s.vcc%d.%u.tmp", f, port::process_id(),
             std::atomic_fetch_add(&seq, 1));
    return true;
}

VPRIV int output_file_write(const char *cwd, const char *path, const char *s,
                            size_t n, int errfd)
{
    std::array<char, 8192> b;
    std::array<char, 8300> t;
    const char *f = driver::path_resolve(cwd, path, b.data(), sizeof(b));
    int fd;

    bool tmp = driver::output_temporary_name(t.data(), sizeof(t), f);

    if (driver::client_is_gone()) {
        port::fd_printf(errfd, "vcc: %s not written: the client has gone\n",
                        path);
        return 1;
    }

    fd = port::fd_open(t.data(),
                       port::OPEN_WRITE | port::OPEN_CREATE | port::OPEN_TRUNC |
                           port::OPEN_CLOEXEC,
                       0666);
    if (fd >= 0 && tmp)
        driver::output_mode_set(fd);
    if (fd < 0 || driver::output_write_all(fd, s, n) || port::fd_close(fd) ||
        (tmp && rename(t.data(), f))) {
        int e = errno;

        port::fd_printf(errfd, "vcc: error: cannot write %s: %s\n", path,
                        strerror(e));
        if (fd >= 0 && tmp)
            port::path_remove(t.data());
        return 1;
    }
    return 0;
}

VPRIV int output_write(const char *cwd, const char *out, int outfd,
                       const char *s, size_t n, int errfd)
{
    if (out && strcmp(out, "-"))
        return driver::output_file_write(cwd, out, s, n, errfd);
    if (driver::output_write_all(outfd, s, n)) {
        return 1;
    }
    return 0;
}

/* phase times over all -c jobs (ns): front end + codegen, assembler, finish + write */
std::atomic<unsigned long long> compile_nanoseconds, emit_nanoseconds,
    object_nanoseconds, object_bytes, tokens_taken, tokens_skipped;
thread_local port::Perf phase_counters[driver::DriverPhaseCount];

VPRIV unsigned long long clock_nanoseconds()
{
    timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<unsigned long long>(ts.tv_sec) * 1000000000ull +
           static_cast<unsigned long long>(ts.tv_nsec);
}

/*
 * a job's object state: assembler, ELF writer, serialised output; from a
 * process-wide pool, so it outlives threads (vpp --batch starts some per pass)
 */

thread_local as::Context *assembler;
thread_local obj::ElfObj *object;
thread_local uint8_t *object_buffer;
#define DRIVER_OBJECT_BUFFER_CAPACITY ((size_t)1 << 32)

struct ObjectState;
static struct ObjectState {
    as::Context *assembler;
    obj::ElfObj *object;
    uint8_t *buffer;
    driver::ObjectState *next;
} *object_state_free_list;
static thread_local driver::ObjectState *object_state_current;
static port::Mutex object_state_lock = PORT_MUTEX_INIT;

VPRIV void object_state_acquire()
{
    driver::ObjectState *s;

    if (driver::object_state_current)
        return;
    port::mutex_lock(&driver::object_state_lock);
    s = driver::object_state_free_list;
    if (s)
        driver::object_state_free_list = s->next;
    port::mutex_unlock(&driver::object_state_lock);
    if (!s) {
        s = static_cast<driver::ObjectState *>(calloc(1, sizeof(*s)));
        s->assembler = as::as_new();
        s->object = obj::elf_new();
        s->buffer = static_cast<uint8_t *>(port::vreserve(
            DRIVER_OBJECT_BUFFER_CAPACITY, "cannot map the object buffer"));
    }
    driver::object_state_current = s;
    driver::assembler = s->assembler, driver::object = s->object,
    driver::object_buffer = s->buffer;
}

VPRIV void object_state_release()
{
    driver::ObjectState *s = driver::object_state_current;

    if (!s)
        return;
    driver::object_state_current = nullptr;
    driver::assembler = nullptr, driver::object = nullptr,
    driver::object_buffer = nullptr;
    port::mutex_lock(&driver::object_state_lock);
    s->next = driver::object_state_free_list;
    driver::object_state_free_list = s;
    port::mutex_unlock(&driver::object_state_lock);
}

/* lay out driver_object and write it to out */

VPRIV int object_write(const char *cwd, const char *out, int outfd, int errfd,
                       int macho)
{
    unsigned long long t0 = driver::clock_nanoseconds();
    port::Perf v0 = port::performance_now();
    size_t n;
    if (macho) {
        n = obj::macho_finish(driver::object);
    } else {
        n = obj::elf_finish(driver::object);
    }
    int r;

    if (!n || driver::object->has_err) {
        const char *selected;
        if (driver::object->err[0]) {
            selected = driver::object->err;
        } else {
            selected = "cannot lay out the object";
        }
        port::fd_printf(errfd, "vcc: error: %s\n", selected);
        return 1;
    }
    if (n > DRIVER_OBJECT_BUFFER_CAPACITY) {
        port::fd_printf(errfd, "vcc: error: object too large\n");
        return 1;
    }
    if (macho)
        obj::macho_emit(driver::object, driver::object_buffer);
    else
        obj::elf_emit(driver::object, driver::object_buffer);
    r = driver::output_write(
        cwd, out, outfd, reinterpret_cast<const char *>(driver::object_buffer),
        n, errfd);
    driver::object_nanoseconds += driver::clock_nanoseconds() - t0;
    driver::phase_add(driver::DriverPhaseObject, v0);
    driver::object_bytes += n;
    return r;
}

/* the default object name: the source's basename with .o */
VPRIV const char *object_name(const char *main_file, char *buf, size_t cap)
{
    const char *b;
    if (strrchr(main_file, '/')) {
        b = strrchr(main_file, '/') + 1;
    } else {
        b = main_file;
    }
    const char *dot = strrchr(b, '.');

    int selected;
    if (dot) {
        selected = static_cast<int>(dot - b);
    } else {
        selected = static_cast<int>(static_cast<long>(strlen(b)));
    }
    snprintf(buf, cap, "%.*s.o", selected, b);
    return buf;
}

} // namespace driver
