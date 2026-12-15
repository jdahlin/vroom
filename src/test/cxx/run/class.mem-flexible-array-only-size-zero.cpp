/* A class whose data members are all flexible array members has size 0
   with clang and GCC ([ext:gnu_flexible_array]). */

struct Flexible {
    int values[];
};
static_assert(sizeof(Flexible) == 0);
struct Holder {
    int n;
    Flexible f;
};
int main()
{
    if (sizeof(Flexible) != 0)
        return 1;
    if (sizeof(Holder) != sizeof(int))
        return 2;
    return 0;
}
