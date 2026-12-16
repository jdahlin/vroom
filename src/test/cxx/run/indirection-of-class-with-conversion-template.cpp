/* cxx-run-flags: -std=c++20 */
/* [over.built]/6: operator*(T*) takes the pointer types the operand's
   conversion functions give; a conversion function template gives none
   (clang), so { *t } of a class with templates alone is not valid: the
   concept is false (libstdc++'s __cpp17_iterator over nlohmann's basic_json). */
struct J {
    template <class T> operator T() const
    {
        return T();
    }
};
struct P {
    operator int *() const
    {
        return nullptr;
    }
};
template <class T> concept Derefs = requires(T t) { *t; };
static_assert(!Derefs<J>);
static_assert(Derefs<P>);
template <class T> int f(T) requires Derefs<T>
{
    return 1;
}
template <class T> int f(T)
{
    return 2;
}
int main()
{
    return f(J()) == 2 && f(P()) == 1 ? 0 : 1;
}
