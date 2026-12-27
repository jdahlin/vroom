/* closures and `impl Trait` that rustc refuses */
struct S;
fn eat(_: S) {}
fn call<F: Fn(i32)>(f: F) {
    f(1)
}
fn change<F: FnMut()>(mut f: F) {
    f()
}
fn copy<T: Copy>(_: T) {}

fn captures() {
    let k = 1;
    let f: fn(i32) -> i32 = |x| x + k;
    f(1);
}
fn takes_none() {
    call(|| ());
}
fn takes_another() {
    call(|_: u8| ());
}
fn only_changes() {
    let mut n = 0;
    call(|x| n += x);
}
fn only_once() {
    let s = S;
    change(|| eat(s));
}
fn result() {
    let f = |x: i32| -> i32 { "a" };
    f(1);
}
fn two_arguments() {
    let f = |x: i32| x;
    f(1, 2);
}
fn one_type() {
    let f = |x| x;
    f(1);
    f("a");
}
fn not_mutable() {
    let mut n = 0;
    let f = || n += 1;
    f();
}
fn not_a_loop() {
    loop {
        let f = || break;
        f();
    }
}
fn unknown() {
    let f = |x| ();
}
fn two_closures() {
    let mut f = |x: i32| x + 1;
    f = |x: i32| x + 2;
}
fn no_copy() {
    let mut n = 0;
    copy(|| n += 1);
}
fn opaque() -> impl Copy {
    S
}
fn hidden() -> impl Copy {
    1i32
}
fn not_known() {
    let x: i32 = hidden();
}
fn in_itself(n: u32) -> impl Sized {
    (in_itself(n), 1)
}
fn arguments(_: impl Copy) {}

fn main() {
    captures();
    takes_none();
    takes_another();
    only_changes();
    only_once();
    result();
    two_arguments();
    one_type();
    not_mutable();
    not_a_loop();
    unknown();
    two_closures();
    no_copy();
    opaque();
    not_known();
    in_itself(1);
    arguments::<i32>(1);
}
