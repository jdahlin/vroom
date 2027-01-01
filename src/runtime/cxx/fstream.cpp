// The streams of <fstream>, on the calls of the system.
#include "utf-8.h"
#include <errno.h>
#include <fcntl.h>
#include <fstream>
#include <sys/stat.h>
#include <unistd.h>

namespace std
{
inline namespace __v1
{

static constexpr streamsize usual_size = 32768;
static constexpr streamsize kept =
    8; // (characters that can be put back after a read)

static bool write_all(int fd, const char *p, size_t n)
{
    while (n) {
        const ssize_t k = ::write(fd, p, n);
        if (k < 0) {
            if (errno == EINTR)
                continue;
            return false;
        }
        p += k;
        n -= static_cast<size_t>(k);
    }
    return true;
}
static ssize_t read_some(int fd, void *p, size_t n)
{
    ssize_t k;
    do
        k = ::read(fd, p, n);
    while (k < 0 && errno == EINTR);
    return k;
}

template <class Ch, class Tr> basic_filebuf<Ch, Tr>::basic_filebuf() = default;
template <class Ch, class Tr>
basic_filebuf<Ch, Tr>::basic_filebuf(basic_filebuf &&o)
{
    swap(o);
}
template <class Ch, class Tr>
basic_filebuf<Ch, Tr> &basic_filebuf<Ch, Tr>::operator=(basic_filebuf &&o)
{
    close();
    swap(o);
    return *this;
}
template <class Ch, class Tr> basic_filebuf<Ch, Tr>::~basic_filebuf()
{
    try {
        close();
    } catch (...) { // ([filebuf.cons]/5)
    }
    if (__ours)
        delete[] __buf;
}
template <class Ch, class Tr> void basic_filebuf<Ch, Tr>::swap(basic_filebuf &o)
{
    basic_streambuf<Ch, Tr>::swap(o);
    __v1::swap(__fd, o.__fd);
    __v1::swap(__m, o.__m);
    __v1::swap(__buf, o.__buf);
    __v1::swap(__size, o.__size);
    __v1::swap(__ours, o.__ours);
    for (int i = 0; i != 4; ++i)
        __v1::swap(__rest[i], o.__rest[i]);
    __v1::swap(__nrest, o.__nrest);
}

// [filebuf.members]
template <class Ch, class Tr>
basic_filebuf<Ch, Tr> *basic_filebuf<Ch, Tr>::open(const char *name,
                                                   __openmode m)
{
    if (is_open())
        return nullptr;
    int flags = O_CLOEXEC;
    switch (m & ~(__mode_ate | __mode_binary | __mode_noreplace)) {
    case __mode_out:
    case __mode_out | __mode_trunc:
        flags |= O_WRONLY | O_CREAT | O_TRUNC;
        break;
    case __mode_app:
    case __mode_out | __mode_app:
        flags |= O_WRONLY | O_CREAT | O_APPEND;
        m |= __mode_out;
        break;
    case __mode_in:
        flags |= O_RDONLY;
        break;
    case __mode_in | __mode_out:
        flags |= O_RDWR;
        break;
    case __mode_in | __mode_out | __mode_trunc:
        flags |= O_RDWR | O_CREAT | O_TRUNC;
        break;
    case __mode_in | __mode_app:
    case __mode_in | __mode_out | __mode_app:
        flags |= O_RDWR | O_CREAT | O_APPEND;
        m |= __mode_out;
        break;
    default:
        return nullptr;
    }
    if (m & __mode_noreplace) {
        if (!(flags & O_CREAT))
            return nullptr;
        flags |= O_EXCL;
    }
    const int fd = ::open(name, flags, 0666);
    if (fd == -1)
        return nullptr;
    if (m & __mode_ate && lseek(fd, 0, SEEK_END) == -1) {
        ::close(fd);
        return nullptr;
    }
    __fd = fd;
    __m = m;
    __nrest = 0;
    return this;
}
template <class Ch, class Tr>
basic_filebuf<Ch, Tr> *basic_filebuf<Ch, Tr>::close()
{
    if (!is_open())
        return nullptr;
    struct Closer { // (also when a write throws)
        int &fd;
        bool good = true;
        ~Closer()
        {
            if (fd != -1)
                ::close(fd);
            fd = -1;
        }
    } c{__fd};
    const bool written = __write_out();
    this->setg(nullptr, nullptr, nullptr);
    this->setp(nullptr, nullptr);
    c.good = ::close(__fd) == 0;
    __fd = -1;
    return written && c.good ? this : nullptr;
}

template <class Ch, class Tr> void basic_filebuf<Ch, Tr>::__need_buffer()
{
    if (__buf)
        return;
    if (__size < 2 * kept)
        __size = __size ? 2 * kept : usual_size;
    __buf = new Ch[static_cast<size_t>(__size)];
    __ours = true;
}
template <class Ch, class Tr>
bool basic_filebuf<Ch, Tr>::__write(const Ch *p, size_t n)
{
    if constexpr (sizeof(Ch) == 1) {
        return write_all(__fd, p, n);
    } else {
        char bytes[1024];
        size_t k = 0;
        for (size_t i = 0; i != n; ++i) {
            if (k > sizeof bytes - 4) {
                if (!write_all(__fd, bytes, k))
                    return false;
                k = 0;
            }
            const int m = encode_utf8(static_cast<char32_t>(p[i]), bytes + k);
            if (!m) {
                write_all(__fd, bytes, k);
                return false;
            }
            k += static_cast<size_t>(m);
        }
        return write_all(__fd, bytes, k);
    }
}
template <class Ch, class Tr> bool basic_filebuf<Ch, Tr>::__write_out()
{
    if (this->pptr() == this->pbase())
        return true;
    const bool done = __write(
        this->pbase(), static_cast<size_t>(this->pptr() - this->pbase()));
    this->setp(this->pbase(), this->epptr());
    return done;
}
// how many bytes were read of the file and not yet of the buffer
template <class Ch, class Tr>
typename Tr::off_type basic_filebuf<Ch, Tr>::__back() const
{
    if constexpr (sizeof(Ch) == 1) {
        return this->egptr() - this->gptr();
    } else {
        off_type n = __nrest;
        char bytes[4];
        for (const Ch *p = this->gptr(); p != this->egptr(); ++p)
            n += encode_utf8(static_cast<char32_t>(*p), bytes);
        return n;
    }
}

// [filebuf.virtuals]
template <class Ch, class Tr>
basic_streambuf<Ch, Tr> *basic_filebuf<Ch, Tr>::setbuf(Ch *p, streamsize n)
{
    if (__buf) // (after the first use: what it does is ours to say)
        return this;
    if (p && n >= 2 * kept) {
        __buf = p;
        __size = n;
    } else {
        __size = n < 1 ? 1 : n;
    }
    return this;
}
template <class Ch, class Tr> streamsize basic_filebuf<Ch, Tr>::showmanyc()
{
    if (!is_open() || !(__m & __mode_in))
        return -1;
    struct stat s;
    const off_t at = lseek(__fd, 0, SEEK_CUR);
    if (at == -1 || fstat(__fd, &s) || !S_ISREG(s.st_mode) || sizeof(Ch) != 1)
        return 0;
    return s.st_size > at ? s.st_size - at : -1;
}
template <class Ch, class Tr>
typename Tr::int_type basic_filebuf<Ch, Tr>::underflow()
{
    if (!is_open() || !(__m & __mode_in))
        return Tr::eof();
    if (this->gptr() != this->egptr())
        return Tr::to_int_type(*this->gptr());
    if (this->pbase()) {
        const bool done = __write_out();
        this->setp(nullptr, nullptr);
        if (!done)
            return Tr::eof();
    }
    __need_buffer();
    streamsize keep = this->gptr() - this->eback();
    if (keep > kept)
        keep = kept;
    if (keep)
        Tr::move(__buf + kept - keep, this->gptr() - keep,
                 static_cast<size_t>(keep));
    Ch *const start = __buf + kept;
    streamsize n = 0;
    if constexpr (sizeof(Ch) == 1) {
        n = read_some(__fd, start, static_cast<size_t>(__size - kept));
    } else {
        char bytes[4096];
        size_t room = static_cast<size_t>(__size - kept);
        if (room > sizeof bytes)
            room = sizeof bytes;
        __builtin_memcpy(bytes, __rest, static_cast<size_t>(__nrest));
        // (a character may need more than one read)
        while (!n) {
            const ssize_t k =
                read_some(__fd, bytes + __nrest,
                          (room < 8 ? 8 : room) - static_cast<size_t>(__nrest));
            if (k <= 0)
                break;
            const char *p = bytes, *const end = bytes + __nrest + k;
            __nrest = 0;
            while (p != end) {
                char32_t c;
                const int m = decode_utf8(p, end, c);
                if (m < 0) {
                    __nrest = static_cast<int>(end - p);
                    __builtin_memmove(bytes, p, static_cast<size_t>(__nrest));
                    __builtin_memcpy(__rest, bytes,
                                     static_cast<size_t>(__nrest));
                    break;
                }
                start[n++] = m ? static_cast<Ch>(c) : Ch(0xfffd);
                p += m ? m : 1;
            }
        }
    }
    if (n < 0)
        __throw_system_error(errno, "basic_filebuf::underflow");
    this->setg(start - keep, start, start + n);
    return n ? Tr::to_int_type(*start) : Tr::eof();
}
template <class Ch, class Tr>
typename Tr::int_type basic_filebuf<Ch, Tr>::pbackfail(int_type c)
{
    if (!is_open() || this->gptr() == this->eback())
        return Tr::eof();
    this->gbump(-1);
    if (Tr::eq_int_type(c, Tr::eof()))
        return Tr::not_eof(c);
    *this->gptr() = Tr::to_char_type(c);
    return c;
}
template <class Ch, class Tr>
typename Tr::int_type basic_filebuf<Ch, Tr>::overflow(int_type c)
{
    if (!is_open() || !(__m & __mode_out))
        return Tr::eof();
    if (!this->pbase()) {
        // (the file is where the reading was)
        if (this->eback()) {
            if (const off_type back = __back())
                lseek(__fd, -back, SEEK_CUR);
            this->setg(nullptr, nullptr, nullptr);
            __nrest = 0;
        }
        __need_buffer();
        this->setp(__buf, __buf + __size);
    } else if (this->pptr() == this->epptr() && !__write_out()) {
        return Tr::eof();
    }
    if (Tr::eq_int_type(c, Tr::eof()))
        return Tr::not_eof(c);
    *this->pptr() = Tr::to_char_type(c);
    this->pbump(1);
    return c;
}
template <class Ch, class Tr>
streamsize basic_filebuf<Ch, Tr>::xsgetn(Ch *to, streamsize n)
{
    if constexpr (sizeof(Ch) == 1) {
        // what is larger than the buffer does not pass through it
        const streamsize there = this->egptr() - this->gptr();
        if (is_open() && (__m & __mode_in) && !this->pbase() &&
            n - there >= (__size ? __size : usual_size)) {
            if (there)
                Tr::copy(to, this->gptr(), static_cast<size_t>(there));
            this->setg(nullptr, nullptr, nullptr);
            streamsize done = there;
            while (done != n) {
                const ssize_t k =
                    read_some(__fd, to + done, static_cast<size_t>(n - done));
                if (k < 0)
                    __throw_system_error(errno, "basic_filebuf::xsgetn");
                if (!k)
                    break;
                done += k;
            }
            return done;
        }
    }
    return basic_streambuf<Ch, Tr>::xsgetn(to, n);
}
template <class Ch, class Tr>
streamsize basic_filebuf<Ch, Tr>::xsputn(const Ch *s, streamsize n)
{
    if (!this->pbase() && Tr::eq_int_type(overflow(), Tr::eof()))
        return 0;
    if (n > this->epptr() - this->pptr() && n >= __size)
        return __write_out() && __write(s, static_cast<size_t>(n)) ? n : 0;
    return basic_streambuf<Ch, Tr>::xsputn(s, n);
}
template <class Ch, class Tr>
typename Tr::pos_type basic_filebuf<Ch, Tr>::seekoff(off_type n, __seekdir d,
                                                     __openmode)
{
    const pos_type none = pos_type(off_type(-1));
    if (!is_open() || (sizeof(Ch) != 1 && n && d != __seek_beg))
        return none;
    // where it is: what was read or written stays in the buffer
    if (d == __seek_cur && !n && sizeof(Ch) == 1) {
        const off_type at = lseek(__fd, 0, SEEK_CUR);
        return at == -1
                   ? none
                   : pos_type(at - __back() + (this->pptr() - this->pbase()));
    }
    if (!__write_out())
        return none;
    if (d == __seek_cur)
        n -= __back();
    const off_type at = lseek(__fd, n,
                              d == __seek_beg   ? SEEK_SET
                              : d == __seek_cur ? SEEK_CUR
                                                : SEEK_END);
    if (at == -1)
        return none;
    this->setg(nullptr, nullptr, nullptr);
    this->setp(nullptr, nullptr);
    __nrest = 0;
    return pos_type(at);
}
template <class Ch, class Tr>
typename Tr::pos_type basic_filebuf<Ch, Tr>::seekpos(pos_type p, __openmode m)
{
    return seekoff(off_type(p), __seek_beg, m);
}
template <class Ch, class Tr> int basic_filebuf<Ch, Tr>::sync()
{
    return is_open() && !__write_out() ? -1 : 0;
}
template class basic_filebuf<char>;
template class basic_filebuf<wchar_t>;

#define STREAM(Name, Base, more, mode)                                         \
    template <class Ch, class Tr> Name<Ch, Tr>::Name() : Base<Ch, Tr>(&__b)    \
    {                                                                          \
    }                                                                          \
    template <class Ch, class Tr>                                              \
    Name<Ch, Tr>::Name(const char *s, __openmode m) : Base<Ch, Tr>(&__b)       \
    {                                                                          \
        if (!__b.open(s, m | (more)))                                          \
            this->setstate(ios_base::failbit);                                 \
    }                                                                          \
    template <class Ch, class Tr>                                              \
    Name<Ch, Tr>::Name(Name &&o)                                               \
        : Base<Ch, Tr>(static_cast<Base<Ch, Tr> &&>(o)),                       \
          __b(static_cast<basic_filebuf<Ch, Tr> &&>(o.__b))                    \
    {                                                                          \
        this->set_rdbuf(&__b);                                                 \
    }                                                                          \
    template <class Ch, class Tr>                                              \
    Name<Ch, Tr> &Name<Ch, Tr>::operator=(Name &&o)                            \
    {                                                                          \
        Base<Ch, Tr>::operator=(static_cast<Base<Ch, Tr> &&>(o));              \
        __b = static_cast<basic_filebuf<Ch, Tr> &&>(o.__b);                    \
        return *this;                                                          \
    }                                                                          \
    template <class Ch, class Tr> Name<Ch, Tr>::~Name() = default;             \
    template <class Ch, class Tr> void Name<Ch, Tr>::swap(Name &o)             \
    {                                                                          \
        Base<Ch, Tr>::swap(o);                                                 \
        __b.swap(o.__b);                                                       \
    }                                                                          \
    template <class Ch, class Tr>                                              \
    void Name<Ch, Tr>::open(const char *s, __openmode m)                       \
    {                                                                          \
        if (__b.open(s, m | (more)))                                           \
            this->clear();                                                     \
        else                                                                   \
            this->setstate(ios_base::failbit);                                 \
    }                                                                          \
    template <class Ch, class Tr> void Name<Ch, Tr>::close()                   \
    {                                                                          \
        if (!__b.close())                                                      \
            this->setstate(ios_base::failbit);                                 \
    }                                                                          \
    template class Name<char>;                                                 \
    template class Name<wchar_t>;
STREAM(basic_ifstream, basic_istream, __mode_in, __mode_in)
STREAM(basic_ofstream, basic_ostream, __mode_out, __mode_out)
STREAM(basic_fstream, basic_iostream, __openmode(), __mode_in | __mode_out)

} // namespace __v1
} // namespace std
