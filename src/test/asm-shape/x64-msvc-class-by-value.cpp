/* [impl.clang], Microsoft's ABI (clang's SemaDeclCXX.cpp, canPassInRegisters):
 * a class of at most 8 bytes with a trivial copy constructor is passed in a
 * register though its destructor or move constructor is not trivial, and the
 * callee destroys its copy; a larger one, or one whose copy constructor is not
 * trivial, by address.  A result is in the caller's object when the class has
 * a non-trivial destructor or a constructor the program provides, a template
 * too; a deleted one is not provided.
 *
 * TARGET: x86_64-pc-windows-msvc
 * LEVEL: -O2
 * FLAGS: -std=c++20 -fno-exceptions
 * MATCH: "?small@@YAXUSmall@@@Z": \tmovl\t%ecx, [^\n]*\(%rbp\)\n(?:.*\n)*?[^\n]*"\?\?1Small@@QEAA@XZ"
 * MATCH: "?moved@@YAHUMoved@@@Z": \tmovl\t%ecx, %eax\n
 * MATCH: "?large@@YAHULarge@@@Z": \tmovl\t(8)?\(%\w+\), %\w+\n(?:.*\n)*?[^\n]*"\?\?1Large@@QEAA@XZ"
 * MATCH: "?copied@@YAHUCopied@@@Z": \tmovl\t\(%rcx\), %eax\n
 * MATCH: "?pass@@YAXXZ": \tmovl\t[^\n]*, %ecx\n(?:.*\n)*?[^\n]*"\?small@@YAXUSmall@@@Z"
 * MATCH: "?result@@YA?AUSmall@@XZ": \tmovl\t\$1, %edx\n(?:.*\n)*?[^\n]*"\?\?0Small@@QEAA@H@Z"
 * NO-MATCH: "?result@@YA?AUSmall@@XZ": \tmovl\t[^\n]*\(%rbp\), %eax\n
 * MATCH: "?use@@YAHXZ": \tleaq\t[^\n]*, %rcx\n(?:.*\n)*?[^\n]*"\?result@@YA\?AUSmall@@XZ"
 * MATCH: "?converted@@YA?AUConverted@@XZ": \(%rcx\)
 * MATCH: "?deleted@@YA?AUDeleted@@XZ": \tmovl\t\$7, %eax\n
 */
struct Small {
    int x;
    Small(int);
    ~Small();
};
struct Moved {
    int x;
    Moved(const Moved &) = default;
    Moved(Moved &&);
};
struct Large {
    int x[3];
    ~Large();
};
struct Copied {
    int x;
    Copied(const Copied &);
};
struct Converted {
    int x;
    template <class T> Converted(T x) : x(x)
    {
    }
};
struct Deleted {
    int x;
    Deleted() = default;
    Deleted(int *) = delete;
};

[[gnu::noinline]] void small(Small)
{
}

int moved(Moved m)
{
    return m.x;
}

int large(Large l)
{
    return l.x[2];
}

int copied(Copied c)
{
    return c.x;
}

void pass()
{
    small(Small(1));
}

Converted converted()
{
    return 7;
}

Deleted deleted()
{
    Deleted d;
    d.x = 7;
    return d;
}

[[gnu::noinline]] Small result()
{
    return Small(1);
}

int use()
{
    return result().x;
}
