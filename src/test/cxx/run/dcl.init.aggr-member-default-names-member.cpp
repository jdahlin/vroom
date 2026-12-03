/* [dcl.init.aggr]/5.1: a default member initializer of a class type with
   constructors and a destructor that names another member (this), in an
   aggregate initialized from {} (LLVM's EmitCModelRunner model). */
struct Table {
  long *first;
  Table(long *p, long n) : first(p + n) {}
  Table(const Table &o) : first(o.first) {}
  ~Table() {}
};

struct Model {
  long field;
  const Table table = {&field, 2};
};

template <class T> struct Runner {
  T model = {};
  long *first() { return model.table.first; }
  long *base() { return &model.field; }
};

int main()
{
    Runner<Model> r;
    if (r.model.field != 0)
        return 1;
    if (r.first() != r.base() + 2)
        return 2;
    Model m = {5};
    if (m.table.first != &m.field + 2)
        return 3;
    return 0;
}
