/* constants and byte strings are as many values as they have */
#[derive(PartialEq)]
struct S {
    a: u8,
}
#[derive(PartialEq)]
enum E {
    A(u8),
    B,
}
const ONE: S = S { a: 1 };
const A1: E = E::A(1);
const B: E = E::B;
fn main() {
    match (S { a: 1 }) { ONE => {} }
    match E::B { A1 => {} B => {} }
    match E::B { A1 => {} B => {} E::A(_) => {} }
    let bytes: &[u8] = &[];
    match bytes { b"ab" => {} [_, ..] => {} }
    match bytes { b"" => {} [_, ..] => {} }
    match b"ab" { b"ab" => {} }
    match bytes { b"" => {} b"a" => {} }
    match (bytes, true) { (b"a", true) => {} (_, false) => {} }
}
