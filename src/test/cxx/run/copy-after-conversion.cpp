//% flags -std=c++14
/* [class.conv.fct]/2, CWG2327: before C++17 `To b(from)` calls the
   conversion function and then a constructor, whose call is elided */
static int moves;
struct To {
    To() {}
    To(To &&) { moves++; }
    To(const To &) { moves += 100; }
};
struct From {
    operator To() { return To(); }
};

int main()
{
    From from;
    moves = 0;
    To direct(from);
    return moves;
}
