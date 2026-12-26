/* cxx-run-flags: -std=c++20 -Wno-dangling */
/* T({x}) of an aggregate copies the object that the constructor's parameter
   is bound to: what a reference in that is bound to ends with the
   full-expression ([class.temporary]/6.9).  A variable's own list {x} makes
   it live as long as the variable */
extern "C" int printf(const char *, ...);

struct Loud {
    char name;
    Loud(char c) : name(c) {}
    ~Loud() { printf("~%c ", name); }
};
struct Holds {
    const Loud &loud;
};
struct Outer {
    Holds holds;
};
struct Initialized {
    Holds holds;
    Initialized() : holds({'i'}) { printf("body "); }
};

int main()
{
    Holds direct({'a'});
    printf("1\n");
    Holds copied = Holds({'b'});
    printf("2\n");
    const Holds &bound = Holds({'c'});
    printf("3\n");
    Outer nested({{'d'}});
    printf("4\n");
    Initialized member;
    printf("5\n");
    Holds listed{'e'};
    printf("6\n");
}
