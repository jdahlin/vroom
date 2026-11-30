/* [enum.udecl]/2: a using-enum-declaration of an unscoped enumeration
   introduces its enumerators (declared in the enclosing namespace,
   [basic.scope.enum]/1) into the namespace or block it is in */
namespace bob {
enum colour { red = 3, green = 5 };
}
namespace n {
using enum bob::colour;
}
using enum bob::colour;

int in_block()
{
    using enum bob::colour;
    return green;
}

int main()
{
    if (red + n::green != 8)
        return 1;
    if (in_block() != 5)
        return 2;
    return 0;
}
