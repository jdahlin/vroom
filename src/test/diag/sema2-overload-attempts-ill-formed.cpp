/* diag-vxx-flags: -std=c++20 -fsema2 */
using size_t = decltype(sizeof 0);
namespace std
{
enum class align_val_t : size_t {};
}
/* [expr.new]/18: only an empty set is tried again without the alignment:
   not one whose best function is deleted, nor an ambiguous one */
struct alignas(64) Deleted {
    static void *operator new(size_t, std::align_val_t) = delete;
    static void *operator new(size_t);
};
struct alignas(64) Ambiguous {
    static void *operator new(size_t, std::align_val_t, int, long);
    static void *operator new(size_t, std::align_val_t, long, int);
    static void *operator new(size_t, int, int);
};
void allocate()
{
    (void)new Deleted;
    (void)new (1, 1) Ambiguous;
}
/* each candidate's own reason, in the order declared */
struct S {
};
void f(int, int);
void f(S);
template <class T>
void f(T)
    requires(sizeof(T) == 1);
void f(void *);
void f(int) __attribute__((enable_if(false, "never")));
void f(short) = delete;
void call(double d, short s)
{
    f(&call, 1, 2);
    f(s);
}
