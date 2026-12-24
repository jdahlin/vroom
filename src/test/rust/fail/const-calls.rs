/* what a constant may call (reference.const-eval.const-expr) */
trait Number {
    fn value(&self) -> i32;
}
impl Number for i32 {
    fn value(&self) -> i32 {
        *self
    }
}
fn plain() -> usize {
    3
}
const fn outer() -> usize {
    plain()
}
const METHOD: i32 = 5i32.value();
static CALL: usize = plain();
enum Code {
    A = same(3),
    B = same(3),
}
const fn same(n: isize) -> isize {
    n
}
fn main() {
    let a = [0; plain()];
    outer();
}
