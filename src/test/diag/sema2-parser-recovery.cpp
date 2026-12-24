/* diag-vxx-flags: -std=c++20 -fsema2 */
/* What clang says after a parse the grammar has no rule for, or of names and
   literals the parser alone sees. */
enum class Color;
enum Plain : int;
struct Befriends {
    friend enum class Color;
    friend enum Plain;
    friend enum Unknown;
};

float operator ""_suffix(const char *);
float operator ""reserved(const char *);

struct Same {
    template <typename T> struct Same {};
};
struct Constructor {
    template <typename T> void Constructor() {}
};
struct Aliased {
    template <typename T> using Aliased = T;
};
struct Data {
    template <typename T> static int Data;
};

int *unbounded = new int[]();
inline void operator delete(void *);
void *operator new(__SIZE_TYPE__) noexcept;
void operator delete[](void *) noexcept(false);

auto lambda = [](auto a) { return 5; };
using Closure = decltype(lambda);
template <> auto Closure::operator()(int) const { return 6; }

template <const int *P> struct Pointed {
    static const int n = *P;
};
template <typename T> struct Current {
    static const int n = 1;
    int f() { return Pointed<&n>::n; }
};
int good = Current<int>().f();
