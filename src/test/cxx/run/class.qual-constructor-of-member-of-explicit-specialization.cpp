// [class.qual]/2: MT<d::Obj>::Y::Y names the constructor of Y, a member
// class declared in an explicit specialization of MT and defined outside
// it (LLVM's dsymutil: MappingTraits<DebugMapObject>::YamlDMO::YamlDMO)
namespace y {
class IO {};
template <class T> struct MT;
}
namespace d { struct Obj { int v = 4; }; }
namespace y {
template <> struct MT<d::Obj> {
  struct Y;
  static int m(IO &io, d::Obj &o);
};
}
using namespace y;
struct MT<d::Obj>::Y {
  int f;
  Y(IO &io, d::Obj &o);
  d::Obj denormalize(IO &IO);
};
MT<d::Obj>::Y::Y(IO &io, d::Obj &o) { f = o.v; }
d::Obj MT<d::Obj>::Y::denormalize(IO &IO) { d::Obj r; r.v = f + 1; return r; }
int MT<d::Obj>::m(IO &io, d::Obj &o) { Y y(io, o); return y.denormalize(io).v; }
int main() { IO io; d::Obj o; return MT<d::Obj>::m(io, o) != 5; }
