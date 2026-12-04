// [class.base.init]/9 with [dcl.init.aggr]/5: a member of aggregate class
// type initialized from {} in a default member initializer, the aggregate
// having a zeroed array and a member of non-trivial class type with its own
// default member initializer (llvm's EmitCModelRunner<regalloc_Model1>:
// TGen CompiledModel = {}, a generated Model with int64_t fieldName0[33]
// and const std::map<...> reflectionMap = {...}): built in place
int destroyed = 0;
struct Box {
    Box *self;
    int *p;
    Box(int *q) : self(this), p(q) {}
    Box(const Box &o) : self(this), p(o.p) {}
    ~Box()
    {
        if (self == this)
            destroyed++;
    }
};
class Model {
public:
    int field[3];
    const Box reflection = {&field[1]};
    int operator()() { return field[0] + *reflection.p; }
    bool in_place() const { return reflection.self == &reflection; }
};
template <class TGen> struct Runner {
    TGen CompiledModel = {};
    int count = 2;
};
struct Plain {
    Model model = {};
};

int main()
{
    {
        Runner<Model> r;
        r.CompiledModel.field[1] = 4;
        if (r.CompiledModel() != 4 || !r.CompiledModel.in_place() ||
            r.count != 2)
            return 1;
        Plain p;
        p.model.field[1] = 6;
        if (p.model() != 6 || !p.model.in_place() || p.model.field[2] != 0)
            return 2;
    }
    return destroyed - 2;
}
