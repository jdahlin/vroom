/* [impl.clang] #pragma weak and #pragma redefine_extname: what is defined
   already keeps its name, a function that is overloaded, or in a namespace
   without C language linkage, is not what the pragma names */
extern "C" int printf(const char *, ...);

extern "C" {
int defined_function() { return 1; }
int defined_variable = 2;
inline int defined_inline() { return 3; }
}
#pragma redefine_extname defined_function renamed_function
#pragma redefine_extname defined_variable renamed_variable
#pragma redefine_extname defined_inline renamed_inline
#pragma weak defined_function

#pragma redefine_extname in_namespace renamed_in_namespace
#pragma redefine_extname c_in_namespace renamed_c
#pragma weak overloaded_later
namespace names
{
int in_namespace() { return 4; }
extern "C" int c_in_namespace() { return 5; }
int overloaded_later() { return 6; }
} // namespace names
int overloaded_later(int) { return 7; }
extern "C" int overloaded_later() { return 8; }

int not_c(int);
#pragma weak not_c
int not_c(int) { return 9; }

int main()
{
    printf("%d %d %d\n", defined_function(), defined_variable,
           defined_inline());
    printf("%d %d %d %d %d %d\n", names::in_namespace(),
           names::c_in_namespace(), names::overloaded_later(),
           overloaded_later(1), overloaded_later(), not_c(1));
    return 0;
}
