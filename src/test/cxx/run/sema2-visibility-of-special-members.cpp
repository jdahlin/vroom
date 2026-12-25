/* cxx-run-flags: -std=c++20 -fsema2 */
/* [ext:gnu_attributes]: a member declaration without decl-specifiers, a
   constructor's, destructor's or conversion function's, takes a
   visibility */
#define HIDDEN __attribute__((__visibility__("hidden")))
struct A {
    HIDDEN A() : value(3) {}
    HIDDEN ~A() {}
    HIDDEN operator int() const
    {
        return value;
    }
    int value;
};

int main()
{
    A a;
    return int(a) - 3;
}
