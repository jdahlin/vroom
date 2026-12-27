/* cxx-run-flags: -fexceptions */
// [except.handle]/1: A& and A* denote no abstract class type, so a handler may name them (libstdc++'s
// catch (abi::__forced_unwind&), whose destructor is pure); only the class itself is refused
struct A {
	virtual ~A() = 0;
	virtual int id() const { return 0; }
};
A::~A() {}
struct B : A {
	int id() const override { return 7; }
};
int main() {
	int got = 0;
	try {
		got += 1;
	} catch (const A &a) {
		got += a.id();
	} catch (A &a) {
		got += a.id();
	} catch (A *p) {
		got += p->id();
	} catch (A &) {
		got += 100;
	}
	return got == 1 ? 0 : 1;
}
