/* [ext:gnu_attributes] clang accepts internal_linkage with empty
   parentheses as it does without any: the function has internal linkage and
   is called here */
__attribute__((internal_linkage())) int f()
{
    return 3;
}

__attribute__((internal_linkage)) int g()
{
    return 4;
}

/* an overload of a C-linkage function that has internal linkage by the
   attribute is allowed, as with static */
extern "C" void h(int);
__attribute__((internal_linkage)) void h(double)
{
}

int main()
{
    if (f() + g() != 7)
        return 1;
    h(1.0);
    return 0;
}
