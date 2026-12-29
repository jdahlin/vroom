/* [class.cdtor]/3: `this` converted to a pointer to a virtual base in the
   initializer of another base, before the constructor's own virtual table
   pointers are stored: as a complete object, as a base (given its VTT), and
   through a default argument and a member function call's object. */
struct Shared {
    static Shared *made;
    int value = 7;
    Shared()
    {
        made = this;
    }
};
Shared *Shared::made;

struct Keeps {
    Shared *kept;
    Keeps(Shared *given) : kept(given)
    {
    }
};
struct KeepsReference {
    int read;
    KeepsReference(Shared &given, int more) : read(given.value + more)
    {
    }
};

struct Middle : virtual Shared, Keeps, KeepsReference {
    long own = 1;
    Middle() : Keeps(this), KeepsReference(*this, 1)
    {
    }
};
struct Most : virtual Middle {
    long more = 2;
};
struct Beside {
    virtual ~Beside()
    {
    }
    long pad = 3;
};
struct Far : Beside, Middle {
};

int main()
{
    Middle alone;
    if (alone.kept != Shared::made || alone.read != 8)
        return 1;
    Most most;
    if (most.kept != Shared::made || most.read != 8)
        return 2;
    Far far;
    if (far.kept != Shared::made || far.read != 8)
        return 3;
    return 0;
}
