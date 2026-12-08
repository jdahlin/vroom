/* reads of constants: members of const objects, constexpr pointers and
   pointers to members ([expr.const]), a value-initialized pointer to member
   ([expr.type.conv]/2) */
/* cxx-run-vflags: -fvir-cxx=only */
struct S {
    int x;
    const char *p;
};
static const S table = {7, "yo"};
static constexpr int five = 5;
static constexpr const int *to_five = &five;
static constexpr const char *word = "word";
static constexpr int S::*member = &S::x;
static constexpr int S::*none = nullptr;
using Null = decltype(nullptr);
using Member = int S::*;

__attribute__((noinline)) int read_member()
{
    return table.x * 10 + table.p[1];
}
__attribute__((noinline)) int read_pointers()
{
    return *to_five * 100 + word[3];
}
__attribute__((noinline)) int read_member_pointer(const S &s)
{
    int S::*m = member;
    int S::*n = none;
    int S::*z = Member();
    if (n || z)
        return -1;
    return s.*m;
}
__attribute__((noinline)) const int *read_null()
{
    constexpr Null null = nullptr;
    return null;
}

int main()
{
    if (read_member() != 70 + 'o')
        return 1;
    if (read_pointers() != 500 + 'd')
        return 2;
    if (read_member_pointer(table) != 7)
        return 3;
    if (read_null())
        return 4;
    return 0;
}
