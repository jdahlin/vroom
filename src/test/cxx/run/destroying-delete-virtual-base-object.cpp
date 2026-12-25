/* cxx-run-flags: -std=c++20 -fsema2 */
// [class.dtor]/16, [expr.delete]/10: the destroying operator delete a virtual
// destructor finds in a base takes a pointer to that base, wherever it is in
// the object, a virtual base too
extern "C" int printf(const char *, ...);
using size_t = decltype(sizeof 0);
namespace std { struct destroying_delete_t { explicit destroying_delete_t() = default; }; }
void operator delete(void *) noexcept;
struct Other { virtual void f() {} long z = 7; };
struct Base {
    virtual ~Base() { printf("~Base "); }
    void operator delete(Base *p, std::destroying_delete_t, size_t)
    {
        printf("%ld ", p->a);
        void *whole = dynamic_cast<void *>(p);
        p->~Base();
        ::operator delete(whole);
    }
    long a = 42;
};
struct Second : Other, Base { ~Second() { printf("~Second "); } };
struct Shared : Other, virtual Base { ~Shared() { printf("~Shared "); } };
struct Deeper : Other, Shared { ~Deeper() { printf("~Deeper "); } };
int main()
{
    delete new Second;
    printf("\n");
    delete static_cast<Base *>(new Second);
    printf("\n");
    delete new Shared;
    printf("\n");
    delete static_cast<Shared *>(new Deeper);
    printf("\n");
    Base *base = new Deeper;
    delete base;
    printf("\n");
}
