/* cxx-run-flags: -std=c++23 -Wno-unused-value */
// [dcl.constinit]/2: a constinit reference's binding is checked as a
// constexpr one's: bound to a variable of static storage duration (through
// a comma whose left operand is a reference of unknown referent, P2280R4).
extern int &x;
int y = 3;
constinit int &g = (x, y);
constinit int &h = y;
int &x = y;

int main(int argc, char **)
{
    g += argc;
    return h + x - 8;
}
