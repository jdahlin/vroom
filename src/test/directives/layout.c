//% test compile
//% tags layout regression
//% parametrize (type, size)
//%   char 1
//%   int  4
//%   long 8
//% requires abi=lp64
//% flags -DTYPE=${type} -DSIZE=${size}
//% xfail bug=T-1842 when=opt:2 stage=execute kind=output

_Static_assert(sizeof(TYPE) == SIZE, "size");
