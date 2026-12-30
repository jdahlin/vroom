/* diag-vxx-flags: -std=c++20  -Wall -Werror -Wno-error */
/* the last of -Werror and -Wno-error counts: a warning, as clang */
int sum(int count)
{
    int values[count];
    return sizeof values;
}
