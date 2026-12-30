/* [dcl.array]/1: the bound in a generic lambda's type is a constant
   expression each call has a value of, no variable length array's, in a
   function too.  Boost.Hana's is_valid */
int main()
{
    auto count = [](auto... x) -> char (*)[sizeof...(x)] {
        static char room[sizeof...(x)];
        return &room;
    };
    if (sizeof(*count(1, 2)) != 2 || sizeof(*count('a', 2, 3L)) != 3)
        return 1;
    auto size = [](auto x) -> char (*)[sizeof(x)] {
        static char room[sizeof(x)];
        return &room;
    };
    if (sizeof(*size('a')) != 1 || sizeof(*size(1)) != sizeof(int))
        return 2;
    return 0;
}
