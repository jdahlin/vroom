/* diag-vxx-flags: -std=c++20  */
/* [dcl.init.list]/3.5: {} is value-initialization where a constructor template makes the default constructor, also a
   deleted one: it is no call of the initializer-list constructor */
namespace std
{
template <class T> class initializer_list
{
    const T *first;
    __SIZE_TYPE__ count;
};
} // namespace std
struct Defaulted {
    template <class T = int> Defaulted() = delete;
    Defaulted(std::initializer_list<int>);
};
struct Pack {
    template <class... T> Pack(T...) = delete;
    Pack(std::initializer_list<int>);
};
struct Constrained {
    template <class T = int>
        requires false
    Constrained() = delete;
    Constrained(std::initializer_list<int>);
};
void take(Defaulted);
Defaulted direct{};
Defaulted copied = {};
Pack pack{};
Constrained constrained{};
Defaulted returned()
{
    return {};
}
void passed()
{
    take({});
}
template <class T> concept Made = requires { T{}; };
static_assert(!Made<Defaulted> && !Made<Pack> && Made<Constrained>);
