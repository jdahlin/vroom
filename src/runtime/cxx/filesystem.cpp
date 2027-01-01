// The functions, entries and iterators of <filesystem>, on the calls of the system.
//
// Each function has one body, which tells of an error by its error_code; the form that throws calls it.
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <filesystem>
#include <memory>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>
#include <vector>

namespace std
{
inline namespace __v1
{
namespace filesystem
{

// [fs.class.filesystem.error]
struct filesystem_error::__details {
    int held = 1;
    path first;
    path second;
    string what;
};
filesystem_error::filesystem_error(const string &s, error_code e)
    : filesystem_error(s, path(), path(), e)
{
}
filesystem_error::filesystem_error(const string &s, const path &p, error_code e)
    : filesystem_error(s, p, path(), e)
{
}
filesystem_error::filesystem_error(const string &s, const path &p,
                                   const path &q, error_code e)
    : system_error(e, s),
      __d(new __details{.first = p, .second = q, .what = {}})
{
    string &what = __d->what;
    what = "filesystem error: ";
    what += system_error::what();
    for (const path *each : {&p, &q}) {
        if (each->empty())
            continue;
        what += " [";
        what += each->native();
        what += ']';
    }
}
filesystem_error::filesystem_error(const filesystem_error &o) noexcept
    : system_error(o), __d(o.__d)
{
    __atomic_fetch_add(&__d->held, 1, __ATOMIC_RELAXED);
}
filesystem_error &
filesystem_error::operator=(const filesystem_error &o) noexcept
{
    system_error::operator=(o);
    __atomic_fetch_add(&o.__d->held, 1, __ATOMIC_RELAXED);
    if (__atomic_sub_fetch(&__d->held, 1, __ATOMIC_ACQ_REL) == 0)
        delete __d;
    __d = o.__d;
    return *this;
}
filesystem_error::~filesystem_error() noexcept
{
    if (__atomic_sub_fetch(&__d->held, 1, __ATOMIC_ACQ_REL) == 0)
        delete __d;
}
const path &filesystem_error::path1() const noexcept
{
    return __d->first;
}
const path &filesystem_error::path2() const noexcept
{
    return __d->second;
}
const char *filesystem_error::what() const noexcept
{
    return __d->what.c_str();
}

namespace
{
error_code system_code(int number) noexcept
{
    return error_code(number, system_category());
}
// tells of the error of the last call, if there was one
bool report(bool failed, error_code &e) noexcept
{
    if (failed)
        e = system_code(errno);
    else
        e.clear();
    return !failed;
}
error_code code(errc c) noexcept
{
    return system_code(static_cast<int>(c));
}
// what f gives, or a throw
template <class F, class... Paths>
auto or_throw(const char *name, F f, const Paths &...paths)
{
    error_code e;
    if constexpr (is_void_v<decltype(f(e))>) {
        f(e);
        if (e)
            throw filesystem_error(name, paths..., e);
    } else {
        auto r = f(e);
        if (e)
            throw filesystem_error(name, paths..., e);
        return r;
    }
}

class File
{
    int fd_;

  public:
    explicit File(int fd) noexcept : fd_(fd)
    {
    }
    File(const File &) = delete;
    File &operator=(const File &) = delete;
    ~File()
    {
        if (fd_ != -1)
            ::close(fd_);
    }
    int get() const noexcept
    {
        return fd_;
    }
    bool close() noexcept
    {
        return ::close(exchange(fd_, -1)) == 0;
    }
};

file_status status_of(const struct stat &s) noexcept
{
    file_type t = file_type::unknown;
    switch (s.st_mode & S_IFMT) {
    case S_IFREG:
        t = file_type::regular;
        break;
    case S_IFDIR:
        t = file_type::directory;
        break;
    case S_IFLNK:
        t = file_type::symlink;
        break;
    case S_IFBLK:
        t = file_type::block;
        break;
    case S_IFCHR:
        t = file_type::character;
        break;
    case S_IFIFO:
        t = file_type::fifo;
        break;
    case S_IFSOCK:
        t = file_type::socket;
        break;
    default:
        break;
    }
    return file_status(t, static_cast<perms>(s.st_mode) & perms::mask);
}
bool is_missing(int number) noexcept
{
    return number == ENOENT || number == ENOTDIR;
}
// [fs.op.status]/6
file_status read_status(const path &p, bool follow, struct stat &s,
                        error_code &e) noexcept
{
    const int r = follow ? ::stat(p.c_str(), &s) : ::lstat(p.c_str(), &s);
    if (report(r, e))
        return status_of(s);
    if (is_missing(e.value()))
        return file_status(file_type::not_found);
    return file_status(e.value() == EOVERFLOW ? file_type::unknown
                                              : file_type::none);
}
file_status status_or_throw(const char *name, const path &p, bool follow)
{
    struct stat s;
    error_code e;
    const file_status r = read_status(p, follow, s, e);
    if (r.type() == file_type::none)
        throw filesystem_error(name, p, e);
    return r;
}
bool is_same(const struct stat &x, const struct stat &y) noexcept
{
    return x.st_dev == y.st_dev && x.st_ino == y.st_ino;
}
bool is_newer(const struct stat &x, const struct stat &y) noexcept
{
    return x.st_mtim.tv_sec != y.st_mtim.tv_sec
               ? x.st_mtim.tv_sec > y.st_mtim.tv_sec
               : x.st_mtim.tv_nsec > y.st_mtim.tv_nsec;
}
template <class E> bool has(E options, E option) noexcept
{
    return static_cast<unsigned>(options & option) != 0;
}
} // namespace

file_status status(const path &p, error_code &e) noexcept
{
    struct stat s;
    return read_status(p, true, s, e);
}
file_status symlink_status(const path &p, error_code &e) noexcept
{
    struct stat s;
    return read_status(p, false, s, e);
}
file_status status(const path &p)
{
    return status_or_throw("status", p, true);
}
file_status symlink_status(const path &p)
{
    return status_or_throw("symlink_status", p, false);
}
bool exists(const path &p, error_code &e) noexcept
{
    const file_status s = status(p, e);
    if (status_known(s))
        e.clear();
    return exists(s);
}

// Names of files
path current_path(error_code &e)
{
    char usual[1024];
    if (::getcwd(usual, sizeof usual)) {
        e.clear();
        return path(usual);
    }
    if (errno != ERANGE) {
        report(true, e);
        return path();
    }
    char *const long_one = ::getcwd(nullptr, 0);
    if (!report(!long_one, e))
        return path();
    path r(long_one);
    ::free(long_one);
    return r;
}
void current_path(const path &p, error_code &e) noexcept
{
    report(::chdir(p.c_str()), e);
}
path absolute(const path &p, error_code &e)
{
    e.clear();
    if (p.is_absolute())
        return p;
    path r = current_path(e);
    if (!e)
        r /= p;
    return r;
}
path canonical(const path &p, error_code &e)
{
    char *const real = ::realpath(p.c_str(), nullptr);
    if (!report(!real, e))
        return path();
    path r(real);
    ::free(real);
    return r;
}
path weakly_canonical(const path &p, error_code &e)
{
    // the longest start of p that exists, and the other elements behind it
    path start = p;
    path::iterator i = p.end();
    for (;;) {
        path r = canonical(start.empty() ? path(".") : start, e);
        if (!e) {
            if (i == p.end())
                return r;
            for (; i != p.end(); ++i)
                r /= *i;
            return r.lexically_normal();
        }
        if (!is_missing(e.value()) || i == p.begin())
            return path();
        --i;
        start = start.parent_path(); // (of "a/b/" it is "a/b")
    }
}
path relative(const path &p, const path &base, error_code &e)
{
    const path x = weakly_canonical(p, e);
    if (e)
        return path();
    const path y = weakly_canonical(base, e);
    return e ? path() : x.lexically_relative(y);
}
path proximate(const path &p, const path &base, error_code &e)
{
    const path x = weakly_canonical(p, e);
    if (e)
        return path();
    const path y = weakly_canonical(base, e);
    return e ? path() : x.lexically_proximate(y);
}
path relative(const path &p, error_code &e)
{
    const path base = current_path(e);
    return e ? path() : relative(p, base, e);
}
path proximate(const path &p, error_code &e)
{
    const path base = current_path(e);
    return e ? path() : proximate(p, base, e);
}
path read_symlink(const path &p, error_code &e)
{
    string s;
    for (size_t size = 256;; size *= 2) {
        s.resize(size);
        const ssize_t n = ::readlink(p.c_str(), s.data(), size);
        if (!report(n < 0, e))
            return path();
        if (static_cast<size_t>(n) < size) {
            s.resize(static_cast<size_t>(n));
            return path(static_cast<string &&>(s));
        }
    }
}

static path temp_directory(error_code &e, path &tried)
{
    const char *found = nullptr;
    for (const char *name : {"TMPDIR", "TMP", "TEMP", "TEMPDIR"})
        if ((found = ::getenv(name)))
            break;
    tried = found ? found : "/tmp";
    const file_status s = status(tried, e);
    if (e)
        return path();
    if (!is_directory(s)) {
        e = code(errc::not_a_directory);
        return path();
    }
    return tried;
}
path temp_directory_path(error_code &e)
{
    path tried;
    return temp_directory(e, tried);
}
path temp_directory_path()
{
    error_code e;
    path tried;
    path r = temp_directory(e, tried);
    if (e)
        throw filesystem_error("temp_directory_path", tried, e);
    return r;
}

// New files
bool create_directory(const path &p, error_code &e) noexcept
{
    if (report(::mkdir(p.c_str(), 0777), e))
        return true;
    struct stat s;
    if (e.value() == EEXIST && !::stat(p.c_str(), &s) && S_ISDIR(s.st_mode))
        e.clear();
    return false;
}
bool create_directory(const path &p, const path &like, error_code &e) noexcept
{
    struct stat s;
    const file_status status = read_status(like, true, s, e);
    if (e && !is_missing(e.value()))
        return false;
    if (!is_directory(status)) {
        e = code(errc::not_a_directory);
        return false;
    }
    if (report(::mkdir(p.c_str(), s.st_mode & 07777), e))
        return true;
    if (e.value() == EEXIST && !::stat(p.c_str(), &s) && S_ISDIR(s.st_mode))
        e.clear();
    return false;
}
bool create_directories(const path &p, error_code &e)
{
    // (most often the parent is there, or p itself)
    if (create_directory(p, e))
        return true;
    if (e.value() != ENOENT)
        return false;
    const path parent = p.parent_path();
    if (parent.empty() || parent.native().size() == p.native().size())
        return false;
    const bool is_made = create_directories(parent, e);
    if (e)
        return false;
    // "a/b/" and "a/b/." are the directory that "a/b" is
    const path name = p.filename();
    if (name.empty() || name == ".")
        return is_made;
    return create_directory(p, e);
}
void create_symlink(const path &to, const path &p, error_code &e) noexcept
{
    report(::symlink(to.c_str(), p.c_str()), e);
}
void create_directory_symlink(const path &to, const path &p,
                              error_code &e) noexcept
{
    report(::symlink(to.c_str(), p.c_str()), e);
}
void create_hard_link(const path &to, const path &p, error_code &e) noexcept
{
    report(::link(to.c_str(), p.c_str()), e);
}
void copy_symlink(const path &from, const path &to, error_code &e) noexcept
{
    const path target = read_symlink(from, e);
    if (!e)
        create_symlink(target, to, e);
}

// the bytes of one file to another
static bool copy_bytes(int from, int to) noexcept
{
    constexpr size_t most = size_t(1) << 30;
    bool is_begun = false;
    for (;;) {
        const ssize_t n =
            ::copy_file_range(from, nullptr, to, nullptr, most, 0);
        if (n > 0) {
            is_begun = true;
            continue;
        }
        if (n == 0) {
            if (is_begun)
                return true;
            break; // (an empty file, or one of /proc, whose size is 0 too)
        }
        if (errno == EINTR)
            continue;
        // not between these two file systems
        if (!is_begun)
            break;
        return false;
    }
    char buffer[32768];
    for (;;) {
        const ssize_t n = ::read(from, buffer, sizeof buffer);
        if (n == 0)
            return true;
        if (n < 0) {
            if (errno == EINTR)
                continue;
            return false;
        }
        for (ssize_t done = 0; done != n;) {
            const ssize_t k =
                ::write(to, buffer + done, static_cast<size_t>(n - done));
            if (k >= 0)
                done += k;
            else if (errno != EINTR)
                return false;
        }
    }
}
bool copy_file(const path &from, const path &to, copy_options options,
               error_code &e)
{
    struct stat f, t;
    const file_status from_status = read_status(from, true, f, e);
    if (e)
        return false;
    // (asked first: to open a fifo waits for its writer)
    if (!is_regular_file(from_status)) {
        e = code(errc::not_supported);
        return false;
    }
    const file_status to_status = read_status(to, true, t, e);
    if (e && !is_missing(e.value()))
        return false;
    const bool is_there = exists(to_status);
    if (is_there) {
        if (!is_regular_file(to_status)) {
            e = code(errc::not_supported);
            return false;
        }
        if (is_same(f, t)) {
            e = code(errc::file_exists);
            return false;
        }
        if (has(options, copy_options::skip_existing))
            return false;
        if (has(options, copy_options::update_existing)) {
            if (!is_newer(f, t))
                return false;
        } else if (!has(options, copy_options::overwrite_existing)) {
            e = code(errc::file_exists);
            return false;
        }
    }
    File in(::open(from.c_str(), O_RDONLY | O_CLOEXEC | O_NONBLOCK));
    if (!report(in.get() == -1, e))
        return false;
    File out(
        ::open(to.c_str(), O_WRONLY | O_CREAT | O_CLOEXEC, f.st_mode & 0777));
    if (!report(out.get() == -1, e))
        return false;
    // (either may be another file by now, and the second is not emptied when it is the first)
    if (!report(::fstat(in.get(), &f) || ::fstat(out.get(), &t), e))
        return false;
    if (!S_ISREG(f.st_mode) || !S_ISREG(t.st_mode) || is_same(f, t)) {
        e = code(is_same(f, t) ? errc::file_exists : errc::not_supported);
        return false;
    }
    if (!report((t.st_size && ::ftruncate(out.get(), 0)) ||
                    ::fchmod(out.get(), f.st_mode & 07777) ||
                    !copy_bytes(in.get(), out.get()),
                e))
        return false;
    return report(!out.close(), e);
}

// [fs.op.copy]/4
void copy(const path &from, const path &to, copy_options options, error_code &e)
{
    const bool keeps_links = has(options, copy_options::create_symlinks |
                                              copy_options::skip_symlinks);
    struct stat fs, ts;
    const file_status f = read_status(
        from, !keeps_links && !has(options, copy_options::copy_symlinks), fs,
        e);
    if (e)
        return;
    const file_status t = read_status(to, !keeps_links, ts, e);
    if (e && !is_missing(e.value()))
        return;
    e.clear();
    if (exists(t)) {
        if (is_same(fs, ts)) {
            e = code(errc::file_exists);
            return;
        }
        if (is_directory(f) && is_regular_file(t)) {
            e = code(errc::is_a_directory);
            return;
        }
    }
    if (is_other(f) || is_other(t)) {
        e = code(errc::not_supported);
        return;
    }
    if (is_symlink(f)) {
        if (has(options, copy_options::skip_symlinks))
            return;
        if (!exists(t) && has(options, copy_options::copy_symlinks))
            copy_symlink(from, to, e);
        else
            e = code(exists(t) ? errc::file_exists : errc::not_supported);
    } else if (is_regular_file(f)) {
        if (has(options, copy_options::directories_only))
            return;
        if (has(options, copy_options::create_symlinks))
            create_symlink(from, to, e);
        else if (has(options, copy_options::create_hard_links))
            create_hard_link(from, to, e);
        else if (is_directory(t))
            copy_file(from, to / from.filename(), options, e);
        else
            copy_file(from, to, options, e);
    } else if (is_directory(f)) {
        if (has(options, copy_options::create_symlinks)) {
            e = code(errc::is_a_directory);
            return;
        }
        if (!has(options, copy_options::recursive) &&
            options != copy_options::none)
            return;
        if (!exists(t)) {
            create_directory(to, from, e);
            if (e)
                return;
        }
        directory_iterator i(from, e);
        while (!e && i != directory_iterator()) {
            copy(i->path(), to / i->path().filename(),
                 options | copy_options::__nested, e);
            if (!e)
                i.increment(e);
        }
    }
}

// What a file is like
bool equivalent(const path &p, const path &q, error_code &e) noexcept
{
    struct stat x, y;
    return report(::stat(p.c_str(), &x) || ::stat(q.c_str(), &y), e) &&
           is_same(x, y);
}
unsigned long file_size(const path &p, error_code &e) noexcept
{
    struct stat s;
    const file_status status = read_status(p, true, s, e);
    if (e)
        return static_cast<unsigned long>(-1);
    if (is_regular_file(status))
        return static_cast<unsigned long>(s.st_size);
    e = code(is_directory(status) ? errc::is_a_directory : errc::not_supported);
    return static_cast<unsigned long>(-1);
}
unsigned long hard_link_count(const path &p, error_code &e) noexcept
{
    struct stat s;
    return report(::stat(p.c_str(), &s), e) ? s.st_nlink
                                            : static_cast<unsigned long>(-1);
}
bool is_empty(const path &p, error_code &e)
{
    struct stat s;
    const file_status status = read_status(p, true, s, e);
    if (e)
        return false;
    if (is_directory(status)) {
        const directory_iterator i(p, e);
        return !e && i == directory_iterator();
    }
    if (is_regular_file(status))
        return s.st_size == 0;
    e = code(errc::not_supported);
    return false;
}
file_time_type last_write_time(const path &p, error_code &e) noexcept
{
    struct stat s;
    if (!report(::stat(p.c_str(), &s), e))
        return file_time_type::min();
    return file_time_type(file_time_type::duration(
        static_cast<__int128>(s.st_mtim.tv_sec) * 1000000000 +
        s.st_mtim.tv_nsec));
}
void last_write_time(const path &p, file_time_type t, error_code &e) noexcept
{
    const __int128 since = t.time_since_epoch().count();
    const long rest = static_cast<long>(since % 1000000000);
    const __int128 seconds = since / 1000000000 - (rest < 0);
    timespec times[2];
    times[0].tv_sec = 0;
    times[0].tv_nsec = UTIME_OMIT;
    times[1].tv_sec = static_cast<time_t>(seconds);
    times[1].tv_nsec = rest < 0 ? rest + 1000000000 : rest;
    if (times[1].tv_sec != seconds) {
        e = code(errc::value_too_large);
        return;
    }
    report(::utimensat(AT_FDCWD, p.c_str(), times, 0), e);
}
void permissions(const path &p, perms m, perm_options options, error_code &e)
{
    const bool is_itself = has(options, perm_options::nofollow);
    const bool adds = has(options, perm_options::add),
               removes = has(options, perm_options::remove);
    int flags = 0;
    m &= perms::mask;
    if (is_itself || adds || removes) {
        struct stat s;
        const file_status status = read_status(p, !is_itself, s, e);
        if (e)
            return;
        if (is_symlink(status))
            flags = AT_SYMLINK_NOFOLLOW;
        if (adds)
            m |= status.permissions();
        else if (removes)
            m = status.permissions() & ~m;
    }
    report(::fchmodat(AT_FDCWD, p.c_str(), static_cast<mode_t>(m), flags), e);
}
void resize_file(const path &p, unsigned long size, error_code &e) noexcept
{
    report(::truncate(p.c_str(), static_cast<off_t>(size)), e);
}
space_info space(const path &p, error_code &e) noexcept
{
    constexpr unsigned long unknown = static_cast<unsigned long>(-1);
    struct statvfs s;
    if (!report(::statvfs(p.c_str(), &s), e))
        return {unknown, unknown, unknown};
    const auto bytes = [&](unsigned long blocks) {
        unsigned long r;
        return __builtin_mul_overflow(blocks, s.f_frsize, &r) ? unknown : r;
    };
    return {bytes(s.f_blocks), bytes(s.f_bfree), bytes(s.f_bavail)};
}

// Files that go
void rename(const path &from, const path &to, error_code &e) noexcept
{
    report(::rename(from.c_str(), to.c_str()), e);
}
bool remove(const path &p, error_code &e) noexcept
{
    if (report(::remove(p.c_str()), e))
        return true;
    if (is_missing(e.value()))
        e.clear();
    return false;
}

// Removes what has the name in the directory, and all below it: how many there were.  It goes by descriptors and not by
// paths, so nobody can put a link in the place of a directory and have it followed.
static unsigned long remove_below(int directory, const char *name,
                                  bool may_be_file, error_code &e)
{
    if (may_be_file) {
        if (::unlinkat(directory, name, 0) == 0)
            return 1;
        if (is_missing(errno))
            return 0;
        // (of a directory: EISDIR in Linux, EPERM in POSIX)
        if (errno != EISDIR && errno != EPERM) {
            report(true, e);
            return 0;
        }
    }
    const int refused = errno;
    const int fd = ::openat(directory, name,
                            O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (fd == -1) {
        if (errno == ENOENT)
            return 0;
        const int number = errno;
        if (number == ENOTDIR || number == ELOOP) {
            // no directory: one of a file that may not go, or that came after the directory was read
            if (may_be_file) {
                e = system_code(refused);
                return 0;
            }
            return remove_below(directory, name, true, e);
        }
        // (an empty one may go without being read)
        if (::unlinkat(directory, name, AT_REMOVEDIR) == 0)
            return 1;
        e = system_code(number);
        return 0;
    }
    DIR *const d = ::fdopendir(fd);
    if (!d) {
        report(true, e);
        ::close(fd);
        return 0;
    }
    struct Closer {
        DIR *d;
        ~Closer()
        {
            ::closedir(d);
        }
    } closer{d};
    unsigned long count = 0;
    for (;;) {
        const unsigned long before = count;
        for (;;) {
            errno = 0;
            const dirent *const entry = ::readdir(d);
            if (!entry) {
                if (errno) {
                    report(true, e);
                    return count;
                }
                break;
            }
            if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, ".."))
                continue;
            count +=
                remove_below(fd, entry->d_name, entry->d_type != DT_DIR, e);
            if (e)
                return count;
        }
        if (::unlinkat(directory, name, AT_REMOVEDIR) == 0)
            return count + 1;
        if (errno == ENOENT)
            return count;
        // (some file systems skip entries while others go: read it again as long as that helps)
        if (errno != ENOTEMPTY || count == before) {
            report(true, e);
            return count;
        }
        ::rewinddir(d);
    }
}
unsigned long remove_all(const path &p, error_code &e)
{
    e.clear();
    const unsigned long n = remove_below(AT_FDCWD, p.c_str(), true, e);
    return e ? static_cast<unsigned long>(-1) : n;
}

// The forms that throw
#define ONE(name)                                                              \
    auto name(const path &p) -> decltype(name(p, declval<error_code &>()))     \
    {                                                                          \
        return or_throw(#name, [&](error_code &e) { return name(p, e); }, p);  \
    }
#define TWO(name)                                                              \
    auto name(const path &p, const path &q)                                    \
        -> decltype(name(p, q, declval<error_code &>()))                       \
    {                                                                          \
        return or_throw(                                                       \
            #name, [&](error_code &e) { return name(p, q, e); }, p, q);        \
    }
ONE(absolute)
ONE(canonical)
ONE(weakly_canonical)
ONE(read_symlink)
ONE(create_directories)
ONE(create_directory)
ONE(file_size)
ONE(hard_link_count)
ONE(is_empty)
ONE(last_write_time)
ONE(remove)
ONE(remove_all)
ONE(space)
TWO(relative)
TWO(proximate)
TWO(copy_symlink)
TWO(create_directory)
TWO(create_directory_symlink)
TWO(create_hard_link)
TWO(create_symlink)
TWO(equivalent)
TWO(rename)
#undef ONE
#undef TWO
path current_path()
{
    return or_throw("current_path",
                    [](error_code &e) { return current_path(e); });
}
void current_path(const path &p)
{
    or_throw("current_path", [&](error_code &e) { current_path(p, e); }, p);
}
void copy(const path &from, const path &to, copy_options options)
{
    or_throw(
        "copy", [&](error_code &e) { copy(from, to, options, e); }, from, to);
}
bool copy_file(const path &from, const path &to, copy_options options)
{
    return or_throw(
        "copy_file",
        [&](error_code &e) { return copy_file(from, to, options, e); }, from,
        to);
}
void last_write_time(const path &p, file_time_type t)
{
    or_throw(
        "last_write_time", [&](error_code &e) { last_write_time(p, t, e); }, p);
}
void permissions(const path &p, perms m, perm_options options)
{
    or_throw(
        "permissions", [&](error_code &e) { permissions(p, m, options, e); },
        p);
}
void resize_file(const path &p, unsigned long size)
{
    or_throw("resize_file", [&](error_code &e) { resize_file(p, size, e); }, p);
}

// [fs.class.directory.entry]
void directory_entry::refresh(error_code &e) noexcept
{
    __t = filesystem::symlink_status(__p, e).type();
}
void directory_entry::refresh()
{
    error_code e;
    refresh(e);
    if (__t == file_type::none)
        throw filesystem_error("directory_entry::refresh", __p, e);
}
file_status directory_entry::__type() const
{
    if (__t == file_type::none || __t == file_type::symlink)
        return filesystem::status(__p);
    return file_status(__t);
}
file_status directory_entry::__type(error_code &e) const noexcept
{
    if (__t == file_type::none || __t == file_type::symlink)
        return filesystem::status(__p, e);
    if (__t == file_type::not_found)
        e = code(errc::no_such_file_or_directory);
    else
        e.clear();
    return file_status(__t);
}
bool directory_entry::is_symlink() const
{
    return __t == file_type::none ? filesystem::is_symlink(__p)
                                  : __t == file_type::symlink;
}
bool directory_entry::is_symlink(error_code &e) const noexcept
{
    if (__t == file_type::none)
        return filesystem::is_symlink(__p, e);
    if (__t == file_type::not_found)
        e = code(errc::no_such_file_or_directory);
    else
        e.clear();
    return __t == file_type::symlink;
}

// [fs.class.directory.iterator], [fs.class.rec.dir.itr]
void __walk::__set(directory_entry &entry, file_type t) noexcept
{
    entry.__t = t;
}
string &__walk::__characters(directory_entry &entry) noexcept
{
    return entry.__p.__s;
}
file_type __walk::__type(const directory_entry &entry) noexcept
{
    return entry.__t;
}

namespace
{
file_type type_of(unsigned char t) noexcept
{
    switch (t) {
    case DT_REG:
        return file_type::regular;
    case DT_DIR:
        return file_type::directory;
    case DT_LNK:
        return file_type::symlink;
    case DT_BLK:
        return file_type::block;
    case DT_CHR:
        return file_type::character;
    case DT_FIFO:
        return file_type::fifo;
    case DT_SOCK:
        return file_type::socket;
    default: // (not every file system says it)
        return file_type::none;
    }
}

// The directories that are open, each in the one before.  The entry's path is the only one: a directory in it is how many of
// its characters belong to that.
struct Walk : __walk {
    struct Level {
        DIR *directory;
        size_t prefix; // with the separator
    };
    vector<Level> levels;

    explicit Walk(directory_options o) noexcept : __walk(o)
    {
    }
    Walk(const Walk &) = delete;
    Walk &operator=(const Walk &) = delete;
    ~Walk()
    {
        while (!levels.empty())
            leave();
    }
    bool is_skipped(int number) const noexcept
    {
        return number == EACCES &&
               has(__o, directory_options::skip_permission_denied);
    }
    // goes into the directory that is the entry: false when it cannot
    bool enter(const char *name, int flags, error_code &e)
    {
        const int from =
            levels.empty() ? AT_FDCWD : ::dirfd(levels.back().directory);
        const int fd =
            ::openat(from, name, O_RDONLY | O_DIRECTORY | O_CLOEXEC | flags);
        DIR *const d = fd == -1 ? nullptr : ::fdopendir(fd);
        if (!d) {
            if (!is_skipped(errno))
                report(true, e);
            if (fd != -1)
                ::close(fd);
            return false;
        }
        string &s = __characters(__e);
        try {
            levels.push_back({d, 0});
        } catch (...) {
            ::closedir(d);
            throw;
        }
        if (s.back() != '/')
            s += '/';
        levels.back().prefix = s.size();
        __depth = static_cast<int>(levels.size()) - 1;
        return true;
    }
    void leave() noexcept
    {
        ::closedir(levels.back().directory);
        levels.pop_back();
        __depth = static_cast<int>(levels.size()) - 1;
    }
    // the entry, if it is a directory to go into [fs.rec.dir.itr.members]/21
    void enter_entry(error_code &e)
    {
        const bool follows =
            has(__o, directory_options::follow_directory_symlink);
        file_type t = __type(__e);
        if (t == file_type::none)
            t = filesystem::symlink_status(__e.path(), e).type();
        if (t == file_type::symlink && follows)
            t = filesystem::status(__e.path(), e).type();
        if (e) {
            if (is_missing(e.value()) || is_skipped(e.value()))
                e.clear();
            return;
        }
        if (t == file_type::directory)
            enter(__e.path().c_str() + levels.back().prefix,
                  follows ? 0 : O_NOFOLLOW, e);
    }
    // the next entry of the directory: false when there is none
    bool read(error_code &e)
    {
        for (;;) {
            errno = 0;
            const dirent *const d = ::readdir(levels.back().directory);
            if (!d) {
                report(errno, e);
                return false;
            }
            const char *const name = d->d_name;
            if (name[0] == '.' && (!name[1] || (name[1] == '.' && !name[2])))
                continue;
            string &s = __characters(__e);
            s.resize(levels.back().prefix);
            s += name;
            __set(__e, type_of(d->d_type));
            return true;
        }
    }
    // ... or of those around it
    bool advance(error_code &e)
    {
        while (!levels.empty()) {
            if (read(e))
                return true;
            if (e)
                return false;
            leave();
        }
        return false;
    }
};
} // namespace

void __walk::__drop(__walk *w) noexcept
{
    if (__atomic_sub_fetch(&w->__held, 1, __ATOMIC_ACQ_REL) == 0)
        delete static_cast<Walk *>(w);
}
__walk *__walk::__open(const path &p, directory_options o, error_code *to)
{
    error_code e;
    unique_ptr<Walk> w(new Walk(o));
    __characters(w->__e) = p.native();
    const bool is_there = w->enter(p.c_str(), 0, e) && w->advance(e);
    if (to)
        *to = e;
    else if (e)
        throw filesystem_error("directory_iterator", p, e);
    return is_there ? w.release() : nullptr;
}
void __walker::__next(bool deep, bool out, error_code *to)
{
    Walk &w = *static_cast<Walk *>(__w);
    error_code e;
    if (out)
        w.leave();
    else if (deep && __pending)
        w.enter_entry(e);
    // (pop() is no increment [fs.rec.dir.itr.members])
    if (!out)
        __pending = true;
    if (!e && w.advance(e)) {
        if (to)
            to->clear();
        return;
    }
    // (the error names no path as an argument, since there was none [fs.err.report]/2)
    string what;
    if (e && !to) {
        what = out ? "pop: " : "operator++: ";
        what += w.__e.path().native();
    }
    __walk::__drop(__w);
    __w = nullptr;
    if (to)
        *to = e;
    else if (e)
        throw filesystem_error(what, e);
}

} // namespace filesystem
} // namespace __v1
} // namespace std
