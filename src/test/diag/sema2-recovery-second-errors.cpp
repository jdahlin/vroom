/* What follows a first error, as clang reports it: a second error of its own
   is said, one that only follows from the first is not. */
struct Plain { int x; };
void arrow(Plain p) { (void)p->y; }

template <class T> struct Undefined; // the template
Undefined<int>::type of_undefined;

template <int I, class... T> struct Picked { using type = T...[I]; };
Picked<3, int>::type past_the_pack;

template <class T> struct Bound {
    static_assert(sizeof(T) == 1, "one byte");
    explicit Bound(T);
};
Bound<int> silent(2);

struct Holder {
    int &r;
    template <class T> Holder(T &&t) : r(t.none) { static_assert(sizeof(T) == 1, "body"); }
};
int number;
Holder held(number);

struct Deleted { template <class T> int operator()(T &&) const = delete; };
void call(const Deleted &d) { d(1); }

template <class T> [[clang::no_specializations("not yours")]] constexpr bool is_mine = false;
template <> constexpr bool is_mine<int> = true;

struct From { operator char *() const; };
int cast = static_cast<int>(From());

const Plain constant();
void assign() { constant() = Plain{}; }

Plain returned() { return 1; }

template <class T, unsigned long N> struct Span { template <unsigned long O> auto sub() -> int (&)[N - O]; };
void sub(Span<int, 2> s) { s.sub<4>(); }
