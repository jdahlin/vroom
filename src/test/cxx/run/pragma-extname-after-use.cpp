/* [impl.clang] #pragma weak and #pragma redefine_extname: a function or variable that is used already keeps its symbol;
   a use in code that is emitted only when needed does not count, and a later definition is weak all the same;
   an overload with C++ language linkage does not take the name of the one with C language linkage */
extern "C" {
int used();
int used_weak();
extern int used_variable;
int declared();
int absent();
}
int before()
{
    return used() + used_weak() + used_variable;
}
inline int call_absent()
{
    return absent();
}
#pragma weak absent
#pragma redefine_extname used never_used
#pragma redefine_extname used_variable never_variable
#pragma redefine_extname declared renamed
#pragma weak used_weak
int after()
{
    return used() + used_weak() + used_variable + declared();
}
#pragma redefine_extname overloaded renamed_overload
int overloaded(int);
extern "C" int overloaded();
int overloaded(int value)
{
    return value;
}
extern "C" {
int used()
{
    return 1;
}
int used_weak()
{
    return 2;
}
int used_variable = 3;
int renamed()
{
    return 4;
}
int renamed_overload()
{
    return 5;
}
}
int main()
{
    if (&absent)
        return call_absent();
    return before() != 6 || after() != 10 || overloaded() != 5 || overloaded(7) != 7;
}
