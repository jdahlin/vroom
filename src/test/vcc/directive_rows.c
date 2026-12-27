//% test run
//% tags directives layout
//% parametrize (type, size)
//%   char 1
//%   short 2
//%   int 4
//%   long 8
//% requires abi=lp64
//% flags -DTYPE=${type} -DSIZE=${size}
/* One program, a case per row of the parametrize above: the sizes of the types
 * (src/bin/vtest/directive.h). */
int main(void)
{
    return sizeof(TYPE) == SIZE ? 0 : 1;
}
