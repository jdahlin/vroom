/* cxx-run-flags: -std=c++98 */
// [dcl.init]/17.6.3 before C++17: copy-initialization from another class
// calls its conversion function; the result initializes the object by
// the copy constructor, which is elided.
static int copies = 0;

struct Target {
    int v;
    Target(int x) : v(x) {}
    Target(const Target &o) : v(o.v) { copies++; }
};

struct Plain {
    int a, b;
};

struct Source {
    int base;
    operator Target() const { return Target(base * 2); }
    operator Plain() const
    {
        Plain p;
        p.a = base;
        p.b = base + 1;
        return p;
    }
};

int main()
{
    Source s;
    s.base = 21;
    Target t = s;
    Plain p = s;
    if (t.v != 42)
        return 1;
    if (p.a != 21 || p.b != 22)
        return 2;
    // copies elided or not: as clang (no -fno-elide-constructors)
    return copies > 2 ? 3 : 0;
}
