/* a closure that is written for a bound is of the kind that the bound asks:
   one for FnOnce gives what it has once */
#![allow(unused)]

fn once<F: FnOnce() -> usize>(f: F) -> F {
    f
}
fn mutable<F: FnMut() -> usize>(f: F) -> F {
    f
}
fn plain<F: Fn() -> usize>(f: F) -> F {
    f
}
struct Text(usize);
fn main() {
    let t = Text(1);
    let c = once(move || {
        let of = &t;
        of.0
    });
    c();
    c();
    let t = Text(1);
    let c = mutable(|| t.0);
    c();
    let c = plain(|| t.0);
    c();
    c();
}
