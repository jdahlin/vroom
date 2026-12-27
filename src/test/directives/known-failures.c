/*% xfail when=opt:0 stage=compile why=nested functions, a GCC extension */
/*% skip when=arch:aarch64 why=x86 assembly */
int x;
/*% xfail when=opt:0,2+arch:aarch64 bug=T-8 */
/*% xfail when=opt:1,2+arch:x86_64 bug=T-9 */
