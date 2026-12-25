/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2 T14: [abi:mangling-type] of compound types: pointers, references,
   arrays, functions, cv-qualifiers and the substitutions between them;
   each function is defined, its symbol checked against clang's (the
   .symbols file).  Exit status 0. */
struct S {
};
namespace n {
void inner(int *, S *, int *) {}
}
void pointer(int *) {}
void pointers(int *, int *) {}
void pointer_to_const(const int *) {}
void const_pointer(int *const) {}
void volatile_const(const volatile int *, volatile int *) {}
void pointer_to_pointer(int **, const int *const *) {}
void references(int &, int &&, const int &) {}
void reference_and_pointer(int &, int *, int &) {}
void array_pointer(int (*)[3], int (*)[], const int (*)[2][4]) {}
void array_parameter(int[3], int[]) {}
void function_pointer(int (*)(int), int (*)(int, ...), void (*)()) {}
void function_reference(int (&)(int), int (*)(int)) {}
void function_parameter(int(int)) {}
void returns_pointer(int *(*)(int *)) {}
void classes(S *, S &, const S *) {}
void same_twice(S *, S *) {}
void pointer_to_array_of_pointers(int *(*)[2], int *) {}
void long_pointers(long *, unsigned long *, long *) {}
void nested(int (**)(char), int (*)(char)) {}
int main()
{
    return 0;
}
