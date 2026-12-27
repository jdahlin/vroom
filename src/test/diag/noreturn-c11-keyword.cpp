/* [ext:clang_c11_noreturn]: _Noreturn is of functions alone */
_Noreturn int variable;
struct member {
    _Noreturn int data;
};
void parameter(_Noreturn int);
typedef _Noreturn void name();
_Noreturn _Noreturn void twice();
