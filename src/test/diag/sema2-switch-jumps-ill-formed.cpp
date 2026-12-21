/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: [stmt.dcl]/3, a switch's jump past an initialized declaration;
   [stmt.switch]/2, a case value the switch's type cannot represent; on
   clang's lines and with its messages */
struct Destroyed {
    ~Destroyed();
};
struct Constructed {
    Constructed();
};
int initialized(int x)
{
    switch (x) {
    case 0:
        int y = 4;
    case 1:
        return y;
    }
    return 0;
}
int before_first(int x)
{
    switch (x) {
        int y = 1;
    case 1:
        return y;
    }
    return 0;
}
int destructor(int x)
{
    switch (x) {
    case 0:
        Destroyed d;
    default:
        return 3;
    }
}
int constructor(int x)
{
    switch (x) {
    case 0:
        Constructed c;
    default:
        return 3;
    }
}
int vacuous(int x)
{
    switch (x) {
    case 0:
        int y;
        int a[2];
        static int s = 1;
        {
            int inner = 2;
        }
    case 1:
        return s;
    }
    return 0;
}
/* (well-formed: the unsigned maximum) */
int unsigned_maximum(unsigned x)
{
    switch (x) {
    case 4294967295u:
        return 2;
    }
    return 0;
}
int narrowed(unsigned x)
{
    switch (x) {
    case -1:
        return 1;
    }
    return 0;
}
int too_wide(unsigned char x)
{
    switch (x) {
    case 300:
        return 1;
    }
    return 0;
}
