module shapes;
struct Later { int n = 21; virtual int get() const { return n; } };
void Square::grow() { side++; }
int use(const Later &l) { return l.get(); }
const Later &later() { static Later l; return l; }
extern "C++" int use_later() { return use(later()); }
