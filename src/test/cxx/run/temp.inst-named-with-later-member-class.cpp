/* [temp.inst]/2: a specialization named only, in an alias, with an argument
   naming the class being defined and another a member class defined later,
   is not instantiated at that class's end (V8's SourceTextModule::
   AvailableAncestorsSet, a std::set). */
template <class T> struct Handle { T *p; };
template <class K, class C> struct Set { C compare; int n; };
struct Module {
    struct Compare;
    using Available = Set<Handle<Module>, Compare>;
    static int count(Available *s);
};
struct Module::Compare { int bias; };
int Module::count(Available *s) { return s->n + s->compare.bias; }
int main() { Module::Available a{{2}, 3}; return Module::count(&a) != 5; }
