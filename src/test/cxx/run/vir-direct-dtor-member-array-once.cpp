// [class.dtor]/13 a complete object destructor that may throw: the member array is the base object destructor's to destroy, once
extern "C" int printf(const char *, ...);
static int log[32], n;
struct V { int id; V(int i) : id(i) {} ~V() noexcept(false) { log[n++] = 100 + id; } };
struct M { int id; M() : id(0) {} ~M() noexcept(false) { log[n++] = 200 + id; } };
struct D : virtual V {
    M m[2];
    D() : V(1) {}
    ~D() noexcept(false) { log[n++] = 1; }
};
struct E : D { E() : V(3) {} ~E() noexcept(false) { log[n++] = 2; } };
int main()
{
    { D d; }
    { E e; }
    for (int i = 0; i < n; i++)
        printf("%d ", log[i]);
    printf("\n");
}
