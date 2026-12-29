//% skip when=os:darwin why=Apple's layout of a base class's tail padding and of packed classes differs
/* cxx-run-flags: -std=c++20 */
/* [abi:class-types]: a base that is no POD for layout has its tail
   padding reused (the Itanium ABI) */
class Hidden {
    int secret;
    char c;
  public:
    void set(int v) { secret = v; c = 1; }
    int get() const { return secret + c; }
};
struct Reuse : Hidden { char extra; };
static_assert(sizeof(Reuse) == 8);
static_assert(__builtin_offsetof(Reuse, extra) == 5);

int main()
{
    Reuse u;
    u.set(9);
    u.extra = 7;
    return (u.get() - 10) * 8 + (u.extra - 7) * 16;
}
