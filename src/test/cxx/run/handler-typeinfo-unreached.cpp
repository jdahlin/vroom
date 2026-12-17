// a handler's std::type_info object is emitted where nothing reaches it, as clang
// cxx-run-flags: -fexceptions
class B {}; class E: public B {};
void f();
void test() try {} catch (B &e) { f(); } catch (E &e) { f(); }
void g() { try { f(); } catch (B &e) { f(); } }
void f() {}
int main() { test(); g(); return 0; }
