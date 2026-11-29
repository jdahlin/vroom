/* [temp.inst]/4, [dcl.spec.auto]/12: a deduced-return member of a class
   template specialization whose argument is still incomplete waits for its
   use */
template <class Impl> struct Base {
    int use();
    int in_class() { auto i = isolate(); return i->v; }
    Impl *impl() { return static_cast<Impl *>(this); }
    auto isolate() { return impl()->isolate(); }
};
struct Factory;
extern template struct Base<Factory>;
struct Iso { int v = 4; };
struct Factory : Base<Factory> { Iso iso; Iso *isolate() { return &iso; } };
template <class Impl> int Base<Impl>::use() { return isolate()->v; }
template struct Base<Factory>;
int main() { Factory f; return f.use() != 4 || f.in_class() != 4; }
