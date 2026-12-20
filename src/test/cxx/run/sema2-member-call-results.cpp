/* cxx-run-flags: -std=c++20 -fsema2 */
/* [dcl.init]/17.6.1: an object initialized by a member call returning its
   class: the result is made in the object */
struct S {
    int x;
    S self() { return *this; }
};
int main()
{
    S s;
    s.x = 4;
    S t = s.self();
    return t.x - 4;
}
