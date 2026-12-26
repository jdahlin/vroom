/*% xfail stage=compile why=nested functions, a GCC extension clang does not have either */
/* { dg-require-effective-target label_values } */
/* { dg-additional-options "-std=gnu89" } */
main(){__label__ l;void*x(){return&&l;}goto*x();abort();return;l:exit(0);}
