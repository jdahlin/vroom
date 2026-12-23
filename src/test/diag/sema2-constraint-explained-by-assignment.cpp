/* diag-vxx-flags: -std=c++20 -fsema2 */
/* clang performs an assignment again to explain a constraint it made false,
   and reports its errors: refused here, but only where clang explains one.
   Whether the answer is a remembered one makes no difference
   ([temp.constr.op]/3, [temp.constr.atomic]/3) */
template <class T>
concept Assign = __is_assignable(T, T);
template <class T>
concept Either = Assign<T> || true;
template <class T>
concept Other = true || Assign<T>;
template <class T>
concept No = false;

/* asked the first time, then remembered */
static_assert(Either<int> && false);
static_assert(Either<int> && false);
static_assert(Other<int> && false);
static_assert(!Assign<int> && false);
static_assert((Assign<int> || true) && false);
static_assert(Assign<int> || false);
static_assert(No<int> && Assign<int>);

template <class T>
    requires Either<T> && No<T>
struct Q {
};
Q<int> q;

template <class T>
    requires Either<T> && No<T>
void f(T);
template <class T>
    requires Either<T>
void g(T, T *);
void call()
{
    f(1);
    g(1);
}

/* explained, and so refused */
static_assert(true && Assign<int>);
static_assert(Assign<int> && No<int>);
template <class T>
    requires(Assign<T> || No<T>)
void h(T);
void refused()
{
    h(1);
}
