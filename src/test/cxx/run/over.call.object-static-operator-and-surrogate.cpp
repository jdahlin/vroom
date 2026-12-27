/* [over.match.funcs]/4: the object parameter of a static operator() matches any object, so it is better than a surrogate call function, whose object is converted ([over.call.object]/2) */
struct Both {
    static int operator()() { return 4; }
    using Function = int();
    static int other() { return 9; }
    operator Function *() const { return other; }
};
struct Member {
    int operator()(int) { return 4; }
    using Function = int(int);
    static int other(int) { return 9; }
    operator Function *() { return other; }
};
int main()
{
    Both both;
    const Both constant{};
    Member member;
    if (both() != 4 || constant() != 4 || Both{}() != 4)
        return 1;
    return member(1) - 4;
}
