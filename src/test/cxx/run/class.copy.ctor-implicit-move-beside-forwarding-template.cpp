/* [class.copy.ctor]/8: a class with no user-declared copy, move or
   destructor has an implicit move constructor X(X&&), also where each
   subobject moves by its copy (a base with a virtual destructor has no
   move constructor of its own).  Beside a variadic forwarding constructor
   template, X(X&&) wins for an xvalue as a non-template
   ([over.match.best]/2.4); the template's specialization would initialize
   the aggregate base from the object (LLVM's MachOBuilderLoadCommandImplBase,
   moved when MachOBuilder::addSegment puts a Segment in a std::list) */
extern "C" int printf(const char *, ...);

struct Command {
    unsigned cmd;
    unsigned size;
    unsigned flags;
};

struct Writable {
    virtual ~Writable() = default;
    virtual unsigned written() const { return 1; }
};

struct LoadCommand : Command, Writable {
    LoadCommand() : Command{1, sizeof(Command), 0} {}
    template <typename... Args>
    LoadCommand(Args &&...args)
        : Command{25, sizeof(Command), static_cast<Args &&>(args)...}
    {
    }
    unsigned written() const override { return cmd + size; }
};

template <int N> struct Wrapper : LoadCommand {
    Wrapper() = default;
    template <typename... Args>
    Wrapper(Args &&...args) : LoadCommand(static_cast<Args &&>(args)...)
    {
    }
};

struct Segment : Wrapper<0> {
    int id;
    Segment(int id) : Wrapper<0>(), id(id) { flags = 7; }
};

int main()
{
    Segment s(3);
    Segment t(static_cast<Segment &&>(s));
    LoadCommand a(5u);
    LoadCommand b(static_cast<LoadCommand &&>(a));
    printf("%u %u %u %d %u\n", t.cmd, t.flags, t.written(), t.id, b.flags);
    return 0;
}
