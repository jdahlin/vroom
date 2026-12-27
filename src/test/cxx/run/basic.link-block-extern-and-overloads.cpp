// [basic.link]/6, [basic.scope.block]/2, [namespace.memdef]/3: a block-scope
// extern names the function the namespace declares later (and its definition
// redeclares), a block overload hides the outer ones, and a friend-declared
// function joins its namespace's set when the namespace declares it.
int shadow(int) { return 1; }

int call_block_extern()
{
    int later(int);
    return later(3);
}
int later(int x) { return x + 10; }

int block_overload()
{
    int shadow(int);
    return shadow(2);
}

struct Gate {
    friend int opened(Gate);
};
int opened(Gate) { return 7; }
int opened(int v) { return v; }
int opened(char) { return 8; }

struct Outer {
    struct { int hidden; } member;
    struct Named { int v; };
};

int main()
{
    if (call_block_extern() != 13)
        return 1;
    if (block_overload() != 1)
        return 2;
    if (opened(Gate()) != 7 || opened(5) != 5 || opened('c') != 8)
        return 3;
    Outer o = {};
    o.member.hidden = 4;
    Outer::Named n = {2};
    if (o.member.hidden + n.v != 6)
        return 4;
    return 0;
}
