namespace lib {
struct R { int v; };
struct Ranges {
    int size(R r) { return r.v; }
};
namespace sub { struct Q {}; }
}
namespace lib::sub { using R = long; }
namespace lib { using namespace sub; }
