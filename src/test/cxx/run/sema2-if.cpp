/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [stmt.if] the substatement the condition chooses, an else-if
   chain, an init-statement whose object lives to the end of the
   statement, and the objects of a substatement ([stmt.select]/2) ended
   with it */
int events;
struct Counted {
    int id;
    Counted(int id) : id(id) { events = events * 10 + id; }
    ~Counted() { events = events * 10 + id + 5; }
};

int classify(int x)
{
    if (x < 0)
        return -1;
    else if (x == 0)
        return 0;
    else if (x < 10) {
        return 1;
    }
    return 2;
}

int sign(int *p)
{
    if (!p)
        return 9;
    if (*p > 0 && *p != 7)
        return 1;
    return 0;
}

int main()
{
    if (classify(-5) != -1 || classify(0) != 0 || classify(3) != 1 ||
        classify(50) != 2)
        return 1;
    int seven = 7;
    int three = 3;
    if (sign(0) != 9 || sign(&seven) != 0 || sign(&three) != 1)
        return 2;
    /* the init-statement's object destroyed after the substatement's */
    events = 0;
    if (Counted a(1); a.id == 1)
        Counted b(2);
    if (events != 1276)
        return 3;
    events = 0;
    if (int n = 4; n > 5)
        return 4;
    else
        events = n;
    if (events != 4)
        return 5;
    int x = 0;
    if (x)
        ;
    else
        x = 2;
    if (x != 2)
        return 6;
    return 0;
}
