/* [ext:gnu_attributes] ms_struct and gcc_struct: what clang says of them */
struct Base {};
struct __attribute__((ms_struct)) A : Base { int a : 4; char b : 4; };
struct __attribute__((ms_struct)) B { virtual void f(); int a : 4; };
struct __attribute__((ms_struct)) __attribute__((gcc_struct)) C { int a; };
#pragma ms_struct on
struct D : Base { int a : 4; };
#pragma ms_struct reset
struct E : Base { int a : 4; };
int __attribute__((ms_struct)) f;
