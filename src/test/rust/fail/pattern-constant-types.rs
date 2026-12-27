/* a constant as a pattern is of its own type: nothing is coerced, and no
   reference is looked through */
#[derive(PartialEq)]
struct S {
    a: u8,
}
impl S {
    const N: S = S { a: 1 };
    const BYTES: &'static [u8; 2] = &[1, 2];
    const TEXT: &'static &'static str = &"ab";
}
fn bytes(x: &[u8]) -> u8 {
    match x {
        S::BYTES => 1,
        _ => 0,
    }
}
fn text(x: &str) -> u8 {
    match x {
        S::TEXT => 1,
        _ => 0,
    }
}
fn referred(x: S) -> u8 {
    match &x {
        S::N => 1,
        _ => 0,
    }
}
fn main() {
    bytes(&[]);
    text("");
    referred(S { a: 2 });
}
