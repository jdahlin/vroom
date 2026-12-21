/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [expr.type.conv]: T(expression-list) of a class: no constructor for the
   arguments, an incomplete class */

struct Two {
    Two(int, int);
};

struct Later;

void three()
{
    Two(1, 2, 3);
}

void incomplete()
{
    Later(1);
}
