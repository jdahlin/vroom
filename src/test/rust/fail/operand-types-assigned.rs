/* rust-run-needs: newer std */
/* rust-run-edition: 2021 */
/* operand-types.rs, of assigning operators and type parameters */
fn c(mut x: i32, y: i64, f: f32, mut s: String) {
    x += y;
    x += f;
    x += "a";
    x <<= f;
    x &= true;
    s += 1;
    x += 1.0;
}
fn g<T: PartialEq, U>(a: T, b: U, c: &T, i: i32) where i32: PartialEq<U> {
    let _ = a == b;
}
fn h<T: PartialEq>(a: T, c: &T, i: i32) {
    let _ = &a == a;
    let _ = c == a;
    let _ = a == c;
    let _ = a == i;
}
fn main() {}
