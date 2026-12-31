/* diag-mode: -c */ /* diag-vxx-flags: -std=c++20 --target=x86_64-linux-gnu */
/* [ext:gnu_attributes] ifunc("symbol"): of a function defined here that returns
   a pointer */
extern "C" int not_a_pointer()
{
    return 0;
}
extern "C" int (*choose())();
int variable;
int a() __attribute__((ifunc("nowhere")));
int b() __attribute__((ifunc("choose")));
int c() __attribute__((ifunc("variable")));
int d() __attribute__((ifunc("not_a_pointer")));
