// [temp.param]/10: a redeclaration after the definition adds a default
// template argument (libstdc++'s <memory_resource> for polymorphic_allocator).
namespace pmr {
template<class T> class allocator { public: int size = sizeof(T); };
template<class T = char> class allocator;
}

template<class T, class U> struct Pair { int size = sizeof(T) + sizeof(U); };
template<class T, class U = int> struct Pair;

int main()
{
    pmr::allocator<> a;
    Pair<char> p;
    return (a.size != 1) + (p.size != 5);
}
