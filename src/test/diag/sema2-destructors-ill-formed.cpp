/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [class.dtor]/1: a destructor takes no parameters; [class.copy.ctor]: a
   declared move constructor alone does not copy an lvalue */

struct Takes {
    ~Takes(int);
};

struct MoveOnly {
    MoveOnly();
    MoveOnly(MoveOnly &&);
};

void copy(MoveOnly &from)
{
    MoveOnly to(from);
}
