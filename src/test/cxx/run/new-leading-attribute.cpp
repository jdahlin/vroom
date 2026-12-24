/* cxx-run-flags: -std=c++20 */
/* [impl.clang] clang takes a type attribute before the type's name in a
   new-type-id (WebKit's new (place) NODELETE C(arguments)) */
using size_type = decltype(sizeof 0);
void *operator new(size_type, void *place) noexcept { return place; }
struct S {
    int value;
    S(int v) : value(v) {}
};
template <class T> struct Made {
    static T *make(void *place, int v)
    {
        return new (place) [[clang::annotate_type("webkit.nodelete")]] T(v);
    }
};
int main()
{
    alignas(S) char place[sizeof(S)];
    S *s = new [[clang::annotate_type("webkit.nodelete")]] S(4);
    int four = s->value;
    delete s;
    return Made<S>::make(place, 3)->value + four - 7;
}
