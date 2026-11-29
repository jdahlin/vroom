// [temp.inst]/2: a member class's own member class that specializes a
// template with it (V8's FunctionState::FunctionOrEvalRecordingScope holding
// PointerWithPayload<FunctionState, bool, 1>) is defined once the member
// class is complete
template <class P> struct WithPayload {
  static constexpr int kBits = alignof(P) >= 8 ? 3 : 1;
  static_assert(kBits >= 1);
  P *pointer;
};
template <class T> struct Base {
  class Func {
   public:
    class Recording {
     public:
      WithPayload<Func> state;
    };
    long x = 7;
  };
};

int main() {
  Base<int>::Func f;
  Base<int>::Func::Recording r;
  r.state.pointer = &f;
  return static_cast<int>(r.state.pointer->x) - 7;
}
