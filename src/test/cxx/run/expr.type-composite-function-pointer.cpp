/* [expr.type]/3: the composite pointer type of a pointer to noexcept
   function and a pointer to function is the latter (boringssl's
   system_malloc ? malloc : OPENSSL_malloc); two pointers to different
   arithmetic types have none, so a requirement comparing them is false. */
int one() noexcept { return 1; }
int two() { return 2; }
template <class T, class U>
concept ordered = requires(T *t, U *u) { t < u; };
static_assert(!ordered<int, char>);
static_assert(ordered<int, int>);
int pick(bool first)
{
    int (*f)() = first ? one : two;
    return f();
}
int main() { return pick(true) + pick(false) - 3; }
