/* What is inlined is what another definition cannot replace: the members of an explicitly instantiated template are
 * copies of one definition ([basic.def.odr]), a function written weak is not, though it is a template's or `inline`.
 *
 * Why: V8 instantiates JsonParser<uint8_t> and FactoryBase<Factory> so, and their one-line getters were calls.  And an
 * inline function written weak was inlined, which another file may define otherwise.
 *
 * TARGET: x86_64-linux-gnu
 * FLAGS: -std=c++20
 * COUNT: _Z3useR3BoxIiE: call|jmp: 0
 * COUNT: _Z4weaki: call: 2
 */
template <class T> struct Box {
    T value;
    T *self() { return &value; }
    T get() { return *self(); }
};
template struct Box<int>;
int use(Box<int> &b) { return b.get() + 1; }

template <class T> __attribute__((weak)) T twice(T x) { return x * 2; }
template int twice<int>(int);
inline __attribute__((weak)) int three(int x) { return x * 3; }
int weak(int b) { return twice(b) + three(b); }
