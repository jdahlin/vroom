/* cxx-run-flags: -std=c++20 -fsema2 */
/* cxx-run-requires: os!=windows */
/* [conv.ptr]/1, [conv.lval]/3.1: a glvalue of std::nullptr_t converts to a
   pointer for overload resolution too */
using Null = decltype(nullptr);

struct Made {
    explicit Made(const int *p) : p(p) {}
    Made(const Made &&) = delete;
    const int *p;
};

static int chosen(const int *, int) { return 1; }
static int chosen(int, int) { return 2; }
static int chosen(int Made::*, char) { return 3; }

template <class T, class... A> const int *made(A &&...a)
{
    return T(static_cast<A &&>(a)...).p;
}

int main()
{
    Null null = nullptr;
    if (made<Made>(null) || made<Made>(nullptr))
        return 1;
    if (chosen(null, 1) != 1)
        return 2;
    return chosen(null, 'c') - 3;
}
