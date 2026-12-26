/* rust-fail-flags: --edition=2021 */
/* `mut` makes a binding one by value, and a & in a pattern is for a reference */
#![allow(unused)]

struct Text(u8);

fn moved(p: &(Text, Text)) {
    let (a, mut b) = p;
}
fn values(p: &(u8, Text)) -> u8 {
    let (mut a, _) = p;
    a = 3;
    a
}
fn mutable(p: &mut u8, q: &u8) {
    let &a = p;
    let &mut b = q;
}
fn main() {}
