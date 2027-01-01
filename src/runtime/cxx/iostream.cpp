// cin, cout and the others [iostream.objects]: on the files of <stdio.h>, so that both can be used on the same line.
#include "utf-8.h"
#include <istream>
#include <stdio.h>
#include <unistd.h>

namespace std
{
inline namespace __v1
{

static bool with_stdio = true;

namespace
{
// writes through to a FILE, which has the buffer
template <class Ch> class Output final : public basic_streambuf<Ch>
{
    using Tr = char_traits<Ch>;
    FILE *file_;

  public:
    explicit Output(FILE *f) : file_(f)
    {
    }

  protected:
    typename Tr::int_type overflow(typename Tr::int_type c) override
    {
        if (Tr::eq_int_type(c, Tr::eof()))
            return Tr::not_eof(c);
        const Ch x = Tr::to_char_type(c);
        return xsputn(&x, 1) == 1 ? c : Tr::eof();
    }
    streamsize xsputn(const Ch *s, streamsize n) override
    {
        if constexpr (sizeof(Ch) == 1) {
            return static_cast<streamsize>(
                fwrite(s, 1, static_cast<size_t>(n), file_));
        } else {
            for (streamsize i = 0; i != n; ++i) {
                char b[4];
                const size_t k = static_cast<size_t>(
                    encode_utf8(static_cast<char32_t>(s[i]), b));
                if (!k || fwrite(b, 1, k, file_) != k)
                    return i;
            }
            return n;
        }
    }
    int sync() override
    {
        return fflush(file_) ? -1 : 0;
    }
};
// reads from stdin, a character at a time while the program may use stdin itself
template <class Ch> class Input final : public basic_streambuf<Ch>
{
    using Tr = char_traits<Ch>;
    using Int = typename Tr::int_type;
    static constexpr streamsize size = 16384, kept = 8;
    Ch *buffer_ = nullptr;
    Int last_ = Tr::eof(); // (what uflow gave, for unget)

    Int read()
    {
        const int c = getc(stdin);
        if (c == EOF)
            return Tr::eof();
        if constexpr (sizeof(Ch) == 1) {
            return Tr::to_int_type(static_cast<char>(c));
        } else {
            char b[4] = {static_cast<char>(c)};
            char32_t r;
            int n = 1, k;
            while ((k = decode_utf8(b, b + n, r)) < 0) {
                const int next = getc(stdin);
                if (next == EOF)
                    return Tr::eof();
                b[n++] = static_cast<char>(next);
            }
            return k ? static_cast<Int>(r) : Int(0xfffd);
        }
    }
    bool unread(Int c)
    {
        if constexpr (sizeof(Ch) == 1) {
            return ungetc(static_cast<unsigned char>(Tr::to_char_type(c)),
                          stdin) != EOF;
        } else {
            char b[4];
            int n = encode_utf8(static_cast<char32_t>(c), b);
            while (n)
                if (ungetc(static_cast<unsigned char>(b[--n]), stdin) == EOF)
                    return false;
            return true;
        }
    }

  protected:
    Int underflow() override
    {
        if (this->gptr() != this->egptr())
            return Tr::to_int_type(*this->gptr());
        if constexpr (sizeof(Ch) == 1) {
            if (!with_stdio) {
                if (!buffer_)
                    buffer_ = new Ch[static_cast<size_t>(size)];
                streamsize keep = this->gptr() - this->eback();
                if (keep > kept)
                    keep = kept;
                if (keep)
                    Tr::move(buffer_ + kept - keep, this->gptr() - keep,
                             static_cast<size_t>(keep));
                const ssize_t n =
                    ::read(0, buffer_ + kept, static_cast<size_t>(size - kept));
                Ch *const start = buffer_ + kept;
                this->setg(start - keep, start, start + (n > 0 ? n : 0));
                return n > 0 ? Tr::to_int_type(*start) : Tr::eof();
            }
        }
        const Int c = read();
        if (!Tr::eq_int_type(c, Tr::eof()))
            unread(c);
        return c;
    }
    Int uflow() override
    {
        if (!with_stdio && sizeof(Ch) == 1)
            return basic_streambuf<Ch>::uflow();
        return last_ = read();
    }
    Int pbackfail(Int c) override
    {
        if (this->eback())
            return Tr::eof();
        if (Tr::eq_int_type(c, Tr::eof()))
            c = last_;
        last_ = Tr::eof();
        if (Tr::eq_int_type(c, Tr::eof()) || !unread(c))
            return Tr::eof();
        return c;
    }
};
} // namespace

bool ios_base::sync_with_stdio(bool b)
{
    const bool old = with_stdio;
    with_stdio = b;
    return old;
}
ios_base::Init::~Init()
{
    fflush(stdout);
}

// room for the objects, which the constructor below makes and nothing ends.  (Their names are mangled without a type)
#define ROOM(Type, name) alignas(Type) char name[sizeof(Type)];
ROOM(istream, cin)
ROOM(ostream, cout)
ROOM(ostream, cerr)
ROOM(ostream, clog)
ROOM(wistream, wcin)
ROOM(wostream, wcout)
ROOM(wostream, wcerr)
ROOM(wostream, wclog)
namespace
{
template <class Ch> struct Buffers {
    alignas(Input<Ch>) char in[sizeof(Input<Ch>)];
    alignas(Output<Ch>) char out[sizeof(Output<Ch>)];
    alignas(Output<Ch>) char err[sizeof(Output<Ch>)];
};
constinit Buffers<char> narrow;
constinit Buffers<wchar_t> wide;

template <class Ch>
void start(Buffers<Ch> &b, char *in, char *out, char *err, char *log)
{
    Output<Ch> *const e = new (b.err) Output<Ch>(stderr);
    auto *const i = new (in) basic_istream<Ch>(new (b.in) Input<Ch>);
    auto *const o = new (out) basic_ostream<Ch>(new (b.out) Output<Ch>(stdout));
    auto *const x = new (err) basic_ostream<Ch>(e);
    new (log) basic_ostream<Ch>(e);
    i->tie(o);
    x->tie(o);
    x->setf(__fmt_unitbuf);
}
struct Start {
    Start()
    {
        start(narrow, cin, cout, cerr, clog);
        start(wide, wcin, wcout, wcerr, wclog);
    }
};
// before every initializer of a program, but for one of the same priority
Start all __attribute__((init_priority(101)));
} // namespace

} // namespace __v1
} // namespace std
