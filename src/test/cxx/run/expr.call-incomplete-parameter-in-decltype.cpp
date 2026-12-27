/* [basic.def.odr]/12.9: a parameter of class type is complete where the
   function is called, in an unevaluated operand too: only the return type of
   decltype's own operand need not be ([dcl.type.decltype]/2).  Qt asks this of
   QDebug, declared alone. */
template <class T> T &&declval();
struct Incomplete;
struct S {
};
Incomplete operator<<(Incomplete, const S &);
Incomplete returned(const S &);
void taken(Incomplete);

template <class T, class = void> struct Streams {
    static constexpr bool value = false;
};
template <class T>
struct Streams<T, decltype(void(declval<Incomplete &>() << declval<T>()))> {
    static constexpr bool value = true;
};
static_assert(!Streams<S>::value);

template <class T, class = void> struct Takes {
    static constexpr bool value = false;
};
template <class T> struct Takes<T, decltype(taken(declval<T &>()))> {
    static constexpr bool value = true;
};
static_assert(!Takes<Incomplete>::value);

using Result = decltype(returned(S()));

template <class T>
concept Taken = requires(T &t) { taken(t); };
static_assert(!Taken<Incomplete>);

int main()
{
    Result *p = nullptr;
    return p ? 1 : 0;
}
