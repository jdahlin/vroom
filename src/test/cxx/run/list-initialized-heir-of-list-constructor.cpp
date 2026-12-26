/* cxx-run-flags: -std=c++20 */
/* [dcl.init.list]/3.4: M{} of a class with a default constructor is value-initialized, though M inherits a constructor
   that takes a std::initializer_list */
namespace std
{
template <class E> class initializer_list
{
    const E *first;
    unsigned long count;
};
}
static int defaults, lists;
struct Base {
    Base() { defaults++; }
    Base(std::initializer_list<int>) { lists++; }
};
struct Heir : Base {
    using Base::Base;
};
template <class T> struct Tree {
    Tree() { defaults++; }
    Tree(std::initializer_list<T>) { lists++; }
};
template <class T> struct Map : Tree<T> {
    using tree = Tree<T>;
    using tree::tree;
};
struct Holder {
    Heir heir;
};
static void take(Heir) {}
static void take_map(Map<int>) {}
int main()
{
    Heir a{};
    Heir b = {};
    take({});
    Map<int> c{};
    take_map({});
    Heir *d = new Heir{};
    delete d;
    Heir e[2] = {{}, {}};
    Holder f{};
    if (defaults != 9 || lists != 0)
        return 1;
    Heir g{1, 2};
    Map<int> h{3};
    return defaults != 9 || lists != 2;
}
