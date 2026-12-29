//% flags -std=c++11
/* [over.match.copy]/1.2 before C++17 adds the explicit conversion functions
   for the parameter of a copy or move constructor, and no explicit
   constructor: std::istringstream(argument) is one candidate's, and what only
   a second user-defined conversion makes is no copy */
extern "C" int printf(const char *, ...);

struct Text {
    int size = 0;
    Text(const char *text)
    {
        while (text[size])
            size++;
    }
};
struct Stream {
    int size, mode;
    explicit Stream(int asked = 8) : size(0), mode(asked)
    {
    }
    explicit Stream(const Text &text, int asked = 9)
        : size(text.size), mode(asked)
    {
    }
    Stream(const Stream &) = delete;
    Stream(Stream &&other) : size(other.size), mode(-1)
    {
    }
};
struct Name {
    explicit operator Text() const
    {
        return Text("name");
    }
};

static_assert(__is_constructible(Stream, const char *), "");
static_assert(!__is_constructible(Stream, Name), "");

int main()
{
    const char *argument = "12345";
    Stream named(argument);
    Stream listed{argument};
    printf("%d %d, %d %d, %d %d\n", named.size, named.mode, listed.size,
           listed.mode, Stream(argument).size,
           static_cast<Stream>(argument).mode);
}
