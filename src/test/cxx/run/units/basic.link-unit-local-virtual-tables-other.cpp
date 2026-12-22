// the other unit's class of the same name
namespace {
struct Shape {
    virtual int sides()
    {
        return 4;
    }
};
} // namespace
int other_sides()
{
    Shape s;
    Shape *volatile p = &s;
    return p->sides();
}
