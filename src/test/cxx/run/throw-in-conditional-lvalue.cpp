//% flags -fexceptions
/* [expr.cond]/2.1: a throw-expression beside a glvalue */
int seen;
int &chosen(bool thrown, int &a)
{
    return thrown ? throw 1 : a;
}
int main()
{
    int a = 1;
    (false ? throw 0 : a) = 5;
    try {
        (true ? throw 7 : a) = 6;
    } catch (int i) {
        seen = i;
    }
    chosen(false, a)++;
    return a != 6 || seen != 7;
}
