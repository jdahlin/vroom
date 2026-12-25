/* cxx-run-flags: -std=c++20 -fsema2 */
/* [over.ics.rank]/3.2.2: conversions of one rank are told apart by paragraph
   4's rules (derived-to-base, bool, fixed underlying types) before /3.2.3
   prefers an rvalue reference bound to an rvalue */
struct A {};
struct B : A {};
struct C : B {};
int object(A &&) { return 1; }
int object(const B &) { return 2; }

int qualified(const volatile B *) { return 2; }
int qualified(A *) { return 1; }

int pointer(const A *) { return 1; }
int pointer(B *const &) { return 2; }
int pointer(void *&&) { return 3; }

enum Fixed : short { value };
int promoted(int &&) { return 1; }
int promoted(const short &) { return 2; }

/* (the same class: the rvalue reference is better) */
int same(const B &) { return 1; }
int same(B &&) { return 2; }
int main()
{
    C c;
    if (object(C()) != 2)
        return 1;
    if (qualified(&c) != 2)
        return 2;
    if (pointer(&c) != 2)
        return 3;
    if (promoted(value) != 2)
        return 4;
    if (same(C()) != 2)
        return 5;
    return 0;
}
