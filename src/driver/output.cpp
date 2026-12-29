/*
 * output.c: everything a job writes: files, the per-thread object state, and the object itself.
 *
 * Files are written to a temporary next to the target and renamed over it, so an interrupted or failed
 * job leaves the old file or none, never a torn one (a device or fifo is written in place).    The object state (assembler, ElfObj, 2 GB reserved output
 * buffer) is expensive to build, so a thread takes one from a locked free list at the start of a -c
 * job (driver_object_state_acquire) and returns it at the end (driver_object_state_release); driver_assembler, driver_object and driver_object_buffer are valid in
 * between only.  driver_object_write lays out the object (ELF, or Mach-O for Darwin targets) and writes it
 * with one write.  Failures are reported on the job's error fd and returned as 1.
 */
#include "common/bytes.h"
#include "port/file.h"
#include "port/path.h"
#include "port/clock.h"
#include "port/memory.h"
#include "port/fd.h"
#include "port/job-regions.h"
#include "port/phase-times.h"
#include "port/sync.h"
#include <array>
#include "driver-internal.h"
#include "driver/link-time.h"
#include "port/reserve.h"

namespace driver
{

/* path relative to cwd (if set) */
VPRIV const char *path_resolve(const char *cwd, const char *path, char *buf,
                               size_t cap)
{
    if (!cwd || port::path_is_absolute(path))
        return path;
    snprintf(buf, cap, "%s/%s", cwd, path);
    return buf;
}

/* outputs go to a temporary next to the target, renamed over it when complete:
   an interrupted or failed job leaves the old file or none, never a torn one */

thread_local bool
    direct_output; /* the running job's Environment::direct_output */

VPRIV bool output_temporary_name(char *t, size_t cap, const char *f)
{
    static std::atomic<unsigned> seq;
    port::FileStat st{};

    if (driver::direct_output) {
        snprintf(t, cap, "%s", f);
        return false;
    }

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
    int fd = 0;

    bool tmp = driver::output_temporary_name(t.data(), sizeof(t), f);

    fd = port::file_create(t.data(), 0666);
    if (fd < 0 || !port::file_write_all(fd, s, n) || port::file_close(fd) ||
        (tmp && port::path_rename(t.data(), f))) {
        int e = errno;

        dprintf(errfd, "vcc: error: cannot write %s: %s\n", path, strerror(e));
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
    if (!port::file_write_all(outfd, s, n)) {
        return 1;
    }
    return 0;
}

std::atomic<unsigned long long> object_bytes, tokens_taken, tokens_skipped;

VPRIV unsigned long long clock_nanoseconds()
{
    return static_cast<unsigned long long>(port::clock_seconds() * 1e9);
}

/*
 * a job's object state: assembler, ELF writer, serialised output; from a
 * process-wide pool, so it outlives threads (v++ --batch starts some per pass)
 */

thread_local as::Context *assembler;
thread_local obj::ElfObj *object;
thread_local uint8_t *object_buffer;
#define DRIVER_OBJECT_BUFFER_CAPACITY ((size_t)1 << 31)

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
    driver::ObjectState *s = nullptr;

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

/* lay out driver_object in object_buffer: its size; 0: an error, reported */
static size_t object_make(int errfd, int macho)
{
    size_t n = 0;
    if (macho) {
        n = obj::macho_finish(driver::object);
    } else {
        n = obj::elf_finish(driver::object);
    }

    if (!n || driver::object->has_err) {
        const char *selected = nullptr;
        if (driver::object->err[0]) {
            selected = driver::object->err;
        } else {
            selected = "cannot lay out the object";
        }
        dprintf(errfd, "vcc: error: %s\n", selected);
        return 0;
    }
    if (n > DRIVER_OBJECT_BUFFER_CAPACITY) {
        dprintf(errfd, "vcc: error: object too large\n");
        return 0;
    }
    if (macho)
        obj::macho_emit(driver::object, driver::object_buffer);
    else
        obj::elf_emit(driver::object, driver::object_buffer);
    return n;
}

static void object_buffer_trim(size_t n)
{
    if (port::job_region_trim_scratch) {
        size_t page = port::page_size();
        size_t keep = common::align_up_power(port::job_region_keep_bytes, page);
        if (n > keep) {
            size_t drop = common::align_up_power(n - keep, page);
            port::vaddress_drop(driver::object_buffer + keep, drop);
        }
    }
}

/* lay out driver_object and write it to out */

VPRIV int object_write(const char *cwd, const char *out, int outfd, int errfd,
                       int macho)
{
    unsigned long long t0 = driver::clock_nanoseconds();
    port::Perf v0 = port::performance_now();
    const size_t n = driver::object_make(errfd, macho);
    if (!n)
        return 1;
    const int r = driver::output_write(
        cwd, out, outfd, reinterpret_cast<const char *>(driver::object_buffer),
        n, errfd);
    driver::object_buffer_trim(n);
    port::object_nanoseconds += driver::clock_nanoseconds() - t0;
    port::phase_add(port::Phase::Object, v0);
    driver::object_bytes += n;
    return r;
}

VPRIV int object_give(driver::LinkTimeJob *job, int errfd)
{
    const size_t n = driver::object_make(errfd, 0);
    if (!n)
        return 1;
    job->object = static_cast<uint8_t *>(malloc(n));
    if (!job->object)
        common::out_of_memory();
    memcpy(job->object, driver::object_buffer, n);
    job->object_size = n;
    driver::object_buffer_trim(n);
    return 0;
}

/* the default object name: the source's basename with .o */
VPRIV const char *object_name(const char *main_file, char *buf, size_t cap)
{
    const char *b = nullptr;
    if (port::path_last_separator(main_file)) {
        b = port::path_last_separator(main_file) + 1;
    } else {
        b = main_file;
    }
    const char *dot = strrchr(b, '.');

    int selected = 0;
    if (dot) {
        selected = static_cast<int>(dot - b);
    } else {
        selected = static_cast<int>(static_cast<long>(strlen(b)));
    }
    snprintf(buf, cap, "%.*s.o", selected, b);
    return buf;
}

} // namespace driver
