/* [dcl.attr.fallthrough]/1: the next statement executed after the
   fallthrough statement is a labeled one: a static_assert-declaration
   between them executes nothing (libc++'s std::visit). */
int f(int x)
{
    int r = 0;
    switch (x) {
    case 1:
        r += 1;
        [[fallthrough]];
        static_assert(sizeof(int) == 4, "int");
    default:
        r += 2;
    }
    return r;
}
int main() { return f(1) + f(2) - 5; }
