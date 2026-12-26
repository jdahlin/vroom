/*% xfail when=opt:0 stage=compile why=nested functions, a GCC extension */
/*% xfail when=opt:2 bug=T-7 */
/*% skip when=arch:aarch64 why=x86 assembly */
int x;
