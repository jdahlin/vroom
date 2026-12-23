/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.local]/1, [namespace.def]: the injected-class-name of a partial
   specialization written outside the inline namespace its primary template
   is in is a template-name */
namespace outer {
inline namespace v1 {
template <class T> struct Hash {
    int operator()(T) const
    {
        return 1;
    }
};
} // namespace v1
} // namespace outer

template <class T> struct Pointer {
    T *held;
};

namespace outer {
template <class T> struct Hash<Pointer<T>> {
    Hash *self()
    {
        return this;
    }
    int operator()(const Pointer<T> &p) const
    {
        Hash<Pointer<T>> const *same = this;
        return same && Hash<T *>()(p.held) == 1 ? 0 : 1;
    }
};
} // namespace outer

int main()
{
    outer::Hash<Pointer<int>> h;
    Pointer<int> p{nullptr};
    return (*h.self())(p);
}
