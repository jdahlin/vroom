/* diag-vxx-flags: -std=c++26 -Wall */
/* what libc++'s own tests ask of a compiler's diagnostics, in clang's words */

/* -Wdangling: a reference bound to an object that refers to a temporary */
template <class T> struct Pair {
    T first, second;
};
template <class T>
Pair<const T &> both(const T &a [[clang::lifetimebound]],
                     const T &b [[clang::lifetimebound]])
{
    return {a, b};
}
void dangling(int i)
{
    auto &&bound = both(0, i);
    (void)bound;
}

/* -Wunused-value: a C library function has the const attribute */
extern "C" double cbrt(double);
extern "C" double rint(double);
void unused(double d)
{
    cbrt(d);
    rint(d);
    (void)cbrt(d);
}

/* alloc_align: the argument is an alignment, a power of two */
struct Resource {
    void *allocate(unsigned long bytes, unsigned long alignment)
        __attribute__((alloc_align(3)));
};
void *allocate(unsigned long bytes, unsigned long alignment)
    __attribute__((alloc_align(2)));
void alignments(Resource resource, unsigned long n)
{
    (void)resource.allocate(1, 3);
    (void)allocate(1, 3);
    (void)allocate(1, 4);
    (void)allocate(1, n);
}
template <int N> constexpr bool assumed()
{
    char *p = new char[4];
    (void)__builtin_assume_aligned(p, N);
    delete[] p;
    return true;
}
static_assert(assumed<1>());
static_assert(assumed<2>());

/* the type a part of an instantiated type cannot be */
template <class T> struct Atomic {
    _Atomic(T) value;
};
Atomic<_BitInt(4)> atomic;
template <class T, unsigned long N> struct Array {
    T (&get())[N];
};
Array<int, ~0ul> array;

/* the type of a template parameter as it is written */
template <class T> class Private {
    T t;
};
template <class T> struct Holder {
    T t;
};
using Alias = Holder<Private<int>>;
template <Alias a> void structural();

/* ... of an object in a template, unless it names a template parameter */
template <class T> struct Deleted {
    Deleted() = delete;
};
template <class C> void local()
{
    using Same = Holder<C>;
    Deleted<Same> object;
}
template <class C> void parameter()
{
    Deleted<C> object;
}
void instantiated()
{
    local<char>();
    parameter<char>();
}

/* [dcl.init.ref]/5: the qualifiers a reference drops */
void drops(const int &c, volatile int &v, const volatile int &cv)
{
    (void)static_cast<int &>(c);
    int &one = v;
    int &two = cv;
}

/* [dcl.attr.deprecated]: an operator template and its specialization */
template <class T> [[deprecated]] bool operator!=(const T &, const T &)
{
    return true;
}
bool differs = Resource() != Resource();

/* [temp.res]: each type an instantiated statement names */
struct Nothing {
};
template <class T> void names()
{
    using First = typename T::first;
    using Second = typename T::second;
}
template void names<Nothing>();
