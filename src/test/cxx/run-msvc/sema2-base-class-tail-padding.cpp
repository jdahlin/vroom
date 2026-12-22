/* cxx-run-flags: -std=c++20 -fsema2 */
/* [abi:class-types]: no base's tail padding is reused
   (Microsoft's layout) */
class Hidden {
    int secret;
    char c;
  public:
    void set(int v) { secret = v; c = 1; }
    int get() const { return secret + c; }
};
struct Reuse : Hidden { char extra; };
static_assert(sizeof(Reuse) == 12);
static_assert(__builtin_offsetof(Reuse, extra) == 8);

int main()
{
    Reuse u;
    u.set(9);
    u.extra = 7;
    return (u.get() - 10) * 8 + (u.extra - 7) * 16;
}
