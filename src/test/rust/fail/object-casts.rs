/* reference.expressions.operator-expr.type-cast: a pointer keeps what is
   beside its address, so an object's trait has to be the same (E0606). */
trait A {}
trait B: A {}
trait Of<T> {}
struct Around<T: ?Sized>(T);

fn other_trait(p: *const dyn A) {
    let _ = p as *const dyn B;
}
fn other_argument(p: *const dyn Of<u8>) {
    let _ = p as *const dyn Of<u16>;
}
fn without_its_trait(p: *const (dyn A + Send)) {
    let _ = p as *const Around<dyn Send>;
}
fn a_supertrait_inside(p: *const dyn B) {
    let _ = p as *const Around<dyn A>;
}
fn a_length(p: *const [u8]) {
    let _ = p as *const dyn A;
}
fn a_parameter<T: ?Sized, U: ?Sized>(p: *const T) {
    let _ = p as *const U;
}
fn good<T: ?Sized>(a: *const dyn B, p: *const T, s: *const [u8]) {
    let _ = a as *const dyn A;
    let _ = a as *const Around<dyn B>;
    let _ = p as *const Around<T>;
    let _ = s as *const str;
    let _ = s as *const [u64];
    let _ = p as *const u8;
}

fn main() {}
