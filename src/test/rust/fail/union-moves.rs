/* a union's fields are moved, given a value and borrowed together */
#![allow(unused)]

#[derive(Clone, Copy)]
union Both {
    one: i32,
    two: (u8, u8),
}
union Lent<'a> {
    one: &'a mut u8,
    two: &'a mut u16,
}

unsafe fn moved(u: Lent) {
    let a = u.one;
    let b = u.one;
}
unsafe fn moved_with_another(u: Lent) {
    let a = u.one;
    let b = u.two;
}
unsafe fn given_again<'a>(mut u: Lent<'a>, x: &'a mut u16) {
    let a = u.one;
    u.two = x;
    let b = u.one;
}
unsafe fn borrowed() {
    let mut u = Both { one: 1 };
    let a = &mut u.one;
    let b = &mut u.two;
    *a = 1;
}
unsafe fn parts() {
    let mut u = Both { one: 1 };
    let a = &mut u.two.0;
    let b = &mut u.two.1;
    *a = 1;
    let c = &u.two.0;
    u.one = 1;
    let d = *c;
}
unsafe fn empty() {
    let u: Both;
    u.one = 1;
}
unsafe fn empty_part() {
    let mut u: Both;
    u.two.0 = 1;
}
fn main() {}
