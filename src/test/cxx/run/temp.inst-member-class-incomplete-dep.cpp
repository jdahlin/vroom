/* [temp.inst]/2: the implicit instantiation of a class template specialization
   causes the implicit instantiation of the declarations, but not of the
   definitions, of its member classes.  A member class that looks up a name in
   a forward-declared class template specialization must not be instantiated
   until the member class itself is required to be complete (V8's
   MaglevReducer<BaseT>::BranchBuilder using Subgraph<BaseT>::Label). */

template <typename T>
class Subgraph;

template <typename T>
class Reducer {
 public:
  class BranchBuilder {
   public:
    using Label = typename Subgraph<T>::Label;

    explicit BranchBuilder(Label* label) : label_(label) {}
    int value() const { return label_->id; }

   private:
    Label* label_;
  };

  int tag() const { return 7; }
};

int use_reducer_before_subgraph(const Reducer<int>& r) {
  return r.tag();
}

template <typename T>
class Subgraph {
 public:
  struct Label {
    T id;
  };
};

int main() {
  Reducer<int> r;
  if (use_reducer_before_subgraph(r) != 7)
    return 1;
  Subgraph<int>::Label lbl{35};
  Reducer<int>::BranchBuilder bb(&lbl);
  if (bb.value() != 35)
    return 2;
  return (r.tag() + bb.value() == 42) ? 0 : 3;
}
