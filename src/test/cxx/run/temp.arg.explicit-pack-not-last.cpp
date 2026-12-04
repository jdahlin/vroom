// [temp.arg.explicit]/9, [temp.deduct.type]/5.7: emitOp<unsigned>(op, a, l)
// of template <class... Tys> emitOp(int, const Tys &..., Loc): the pack,
// not last, is non-deduced; the explicit arguments give it, so the
// parameters are (int, const unsigned &, Loc) (clang's Opcodes.inc).
struct Loc {
  int line;
};
struct Emitter {
  int code = 0;
  template <typename T> bool emit(const T &v) {
    code = code * 10 + static_cast<int>(v);
    return true;
  }
  template <typename... Tys> bool emitOp(int op, const Tys &...args, Loc l);
  bool emitSet(unsigned a, Loc l) { return emitOp<unsigned>(5, a, l); }
  bool emitPair(unsigned a, char b, Loc l) {
    return emitOp<unsigned, char>(6, a, b, l);
  }
  bool emitNone(Loc l) { return emitOp<>(7, l); }
};
template <typename... Tys>
bool Emitter::emitOp(int op, const Tys &...args, Loc l) {
  emit(op);
  code += l.line;
  return (emit(args) && ...);
}
int main() {
  Emitter e;
  e.emitSet(3, Loc{0});
  if (e.code != 53)
    return 1;
  Emitter f;
  f.emitPair(1, 2, Loc{0});
  if (f.code != 612)
    return 2;
  Emitter g;
  g.emitNone(Loc{1});
  return g.code == 8 ? 0 : 3;
}
