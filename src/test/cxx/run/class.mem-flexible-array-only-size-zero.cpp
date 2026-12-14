/* A class whose data members are all flexible array members has size 0
   with clang and GCC ([ext:gnu_flexible_array]). */
/* the class layout of the two ABIs: Itanium's value, the Microsoft one's */
#ifdef _WIN32
#define ABI(itanium, microsoft) microsoft
#else
#define ABI(itanium, microsoft) itanium
#endif

struct Flexible {
    int values[];
};
static_assert(sizeof(Flexible) == ABI(0, 4));
struct Holder {
    int n;
    Flexible f;
};
int main()
{
    if (sizeof(Flexible) != ABI(0, 4))
        return 1;
    if (sizeof(Holder) != ABI(sizeof(int), 8))
        return 2;
    return 0;
}
