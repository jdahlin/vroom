/* [class.dtor]/14, [namespace.udecl] with -fsema2: X::~X() in a member
   function, and attributes before a using-declaration */
/* cxx-run-flags: -fsema2 */
extern "C" int printf(const char *, ...);

struct Base {
    int *count;
    ~Base() { ++*count; }
};
struct Derived : Base {
    ~Derived() { *count += 10; }
    void end_base() { Base::~Base(); }
    void end() { Derived::~Derived(); }
};
template <class T> struct Holder {
    int *count;
    ~Holder() { *count += sizeof(T); }
    void end() { Holder::~Holder(); }
    void end_too() { this->~Holder(); }
};
namespace names
{
int value = 7;
}
[[deprecated]] using names::value;

int main()
{
    int count = 0;
    {
        Derived d{{&count}};
        d.end_base();
        printf("%d\n", count);
        d.end();
        printf("%d\n", count);
    }
    printf("%d\n", count);
    alignas(Holder<char>) unsigned char place[sizeof(Holder<char>)];
    auto *h = reinterpret_cast<Holder<char> *>(place);
    h->count = &count;
    h->end();
    h->end_too();
    printf("%d\n", count);
    return value - 7;
}
