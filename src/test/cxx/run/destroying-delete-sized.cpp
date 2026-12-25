// [expr.delete]/10: a destroying operator delete that takes the size is
// selected when no other one is there (WebKit's MetaAllocatorHandle)
namespace std {
using size_t = decltype(sizeof(0));
struct destroying_delete_t { explicit destroying_delete_t() = default; };
inline constexpr destroying_delete_t destroying_delete{};
}
extern "C" void free(void *);
extern "C" void *malloc(decltype(sizeof(0)));
int seen;
int destroyed;
struct sized {
    int a[5];
    ~sized() { destroyed++; }
    static void *operator new(std::size_t n) { return malloc(n); }
    static void operator delete(sized *p, std::destroying_delete_t, std::size_t n)
    {
        seen += static_cast<int>(n);
        p->~sized();
        free(p);
    }
};
struct both {
    char c;
    static void *operator new(std::size_t n) { return malloc(n); }
    static void operator delete(both *p, std::destroying_delete_t, std::size_t)
    {
        seen += 1000;
        free(p);
    }
    static void operator delete(both *p, std::destroying_delete_t)
    {
        seen += 1;
        free(p);
    }
};

int main()
{
    delete new sized;
    delete new both;
    return seen - 21 + destroyed - 1;
}
