/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: [basic.scope.block]/3, a controlling statement's names
   redeclared in the outermost block of its controlled statement; on
   clang's lines and with its messages */
int if_init(int x)
{
    if (int y = x; y) {
        int y = 1;
        return y;
    }
    return 0;
}
int for_init()
{
    int x = 0;
    for (int i = 0; i < 1; i++) {
        int i = 2;
        x = i;
    }
    return x;
}
int else_branch(int x)
{
    if (int y = x; y)
        return 1;
    else {
        int y = 2;
        return y;
    }
}
int not_substatement(int x)
{
    for (int i = 0; i < 1; i++)
        int i = 2;
    return x;
}
int block(int x)
{
    int y = 1;
    int y = x;
    return y;
}
/* (well-formed: an inner block, and the enclosing block's names) */
int nested(int x)
{
    int z = x;
    if (int y = x; y) {
        {
            int y = 1;
            return y;
        }
    }
    do {
        int z = 2;
        x = z;
    } while (0);
    while (x) {
        int z = 3;
        x -= z;
    }
    return x;
}
