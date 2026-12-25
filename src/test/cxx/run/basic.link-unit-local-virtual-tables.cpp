// [basic.link]/4, [abi:vague-vtable]: the virtual table of a class of an
// unnamed namespace, and of a specialization for one, is this unit's own:
// another unit's class can have the same name.
/* cxx-run-units: basic.link-unit-local-virtual-tables-other.cpp */
namespace {
struct Shape {
    virtual int sides()
    {
        return 3;
    }
};
} // namespace
int other_sides();

int main()
{
    Shape s;
    Shape *volatile p = &s;
    int wrong = 0;
    wrong += (p->sides() != 3) * 1;
    wrong += (other_sides() != 4) * 2;
    return wrong;
}
