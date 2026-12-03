/* [class.copy.assign]/12-13: the implicitly-defined assignment operator of a class whose member has a by-value operator=(X) (LLVM's IntrusiveRefCntPtr in RopePiece): memberwise, the parameter initialized by the copy or move constructor, for copy and move, nested and in arrays */
static int copies, moves;
struct Ptr {
  int *p = nullptr;
  Ptr() {}
  Ptr(const Ptr &o) : p(o.p) {}
  template <class U> Ptr(U *q) : p(q) {}
  Ptr(Ptr &&o) : p(o.p) { o.p = nullptr; }
  Ptr &operator=(Ptr o) { p = o.p; copies++; return *this; }
};
struct Piece {
  Ptr P;
  unsigned Start = 0, End = 0;
};
struct Both {
  Ptr a;
  Piece b;
  int c[2];
};
struct Moves {
  int x;
  Moves() : x(0) {}
  Moves &operator=(Moves &&o) { x = o.x + 1; moves++; return *this; }
};
struct Holder { Moves m; int y; };
int main() {
  Piece a, b;
  int v;
  b.P.p = &v; b.Start = 3;
  a = b;
  if (a.P.p != &v || a.Start != 3 || copies != 1) return 1;
  a = Piece();
  if (a.P.p != nullptr || copies != 2) return 2;
  Both x, y;
  y.a.p = &v; y.b.End = 9; y.c[1] = 5;
  x = y;
  if (x.a.p != &v || x.b.End != 9 || x.c[1] != 5 || copies != 4) return 3;
  Holder h, k;
  k.y = 7;
  h = static_cast<Holder &&>(k);
  if (h.y != 7 || moves != 1 || h.m.x != 1) return 4;
  Piece arr1[2], arr2[2];
  arr2[1].Start = 4;
  struct W { Piece p[2]; } w1, w2;
  w2.p[1].Start = 8;
  w1 = w2;
  if (w1.p[1].Start != 8 || copies != 6) return 5;
  return 0;
}
