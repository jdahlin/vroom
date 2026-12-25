/* cxx-run-flags: -std=c++14 */
/* [expr.prim.lambda.capture]/7, [impl.clang]: a generic lambda's dependent call
   of a member's name captures this when any overload is a non-static member,
   and no capture is made when all are static (WebKit's bytecode visitors).
   The closure's size shows it */
struct Members {
    int offset = 40;
    static int mixed(char *, int) { return 1; }
    int mixed(int *) { return offset + 2; }
    template <class T> static int patterned(T, int) { return 3; }
    template <class T> int patterned(T *) { return offset + 4; }
    static int fixed(char *) { return 5; }
    static int fixed(int *) { return 6; }

    int check()
    {
        char c = 0;
        int i = 0;
        auto a = [&](auto *p) { return mixed(p); };
        auto b = [&](auto *p) { return mixed(p, 1); };
        auto t = [&](auto *p) { return patterned(p); };
        auto s = [&](auto *p) { return fixed(p); };
        if (sizeof a != sizeof(void *) || sizeof b != sizeof(void *) ||
            sizeof t != sizeof(void *) || sizeof s != 1)
            return 1;
        if (a(&i) != 42 || b(&c) != 1 || t(&c) != 44 || s(&c) != 5 ||
            s(&i) != 6)
            return 2;
        return 0;
    }
};

int main() { return Members().check(); }
