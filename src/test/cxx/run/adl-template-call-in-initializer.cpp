// [basic.lookup.argdep]/8 (C++20): T x(f<U>(a), b), f found by argument-dependent
// lookup, is an initialization, not a function declaration
namespace i {
struct Isolate {};
struct JSObject {};
struct Obj {};
template <class T> struct Handle {
    Handle(T *p, Isolate *) : value(p) {}
    Handle(T *p) : value(p) {}
    T *value;
};
template <class T> T *Cast(Obj *o) { return static_cast<T *>(static_cast<void *>(o)); }
}
namespace wasm {
int run(i::Obj *o, i::Isolate *isolate)
{
    i::Handle<i::JSObject> one(Cast<i::JSObject>(o));
    i::Handle<i::JSObject> two(Cast<i::JSObject>(o), isolate);
    return one.value == two.value ? 0 : 1;
}
}
int main()
{
    i::Obj o;
    i::Isolate isolate;
    return wasm::run(&o, &isolate);
}
