//% skip when=os:darwin why=its assembler names lack Mach-O's underscore
/* [impl.clang] #pragma redefine_extname: an overload with C++ language linkage, declared first, does not take the name
   of the function with C language linkage */
#pragma redefine_extname overloaded renamed_overload
int overloaded(int);
extern "C" int overloaded();
int overloaded(int value)
{
    return value;
}
extern "C" int renamed_overload()
{
    return 5;
}
int main()
{
    return overloaded() != 5 || overloaded(7) != 7;
}
