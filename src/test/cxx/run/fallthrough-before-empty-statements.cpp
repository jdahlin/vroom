/* cxx-run-flags: -std=c++20 */
/* [dcl.attr.fallthrough]/1, [impl.clang]: null statements and empty blocks may stand between it and the label */
static int stepped(int a, bool b)
{
    switch (a) {
    case 0: {
        if (b)
            a++;
        else
            break;
        [[clang::fallthrough]];
        ;
    }
    case 1: {
        a += 2;
        [[fallthrough]];
        ;
        ;
    }
        {
        }
    default:
        return a;
    }
    return a + 10;
}
int main()
{
    return stepped(0, true) != 3 || stepped(0, false) != 10 || stepped(1, true) != 3 || stepped(5, true) != 5;
}
