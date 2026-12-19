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

int main()
{
    if (f() + g() != 7)
        return 1;
    return 0;
}
