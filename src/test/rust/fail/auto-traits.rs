/* reference.special-types-traits.auto-traits */
#![feature(auto_traits, negative_impls)]
#![allow(dead_code)]

auto trait Kept {}
auto trait Shared {}

struct No;
impl !Kept for No {}
struct Part {
    a: u8,
    b: No,
}
struct Around<T>(T);
/* (an impl for some of them: the others do not have it) */
struct Given<T>(No, T);
impl<T: Copy> Kept for Given<T> {}
struct List {
    next: Option<&'static List>,
}
enum Either {
    A(u8),
    B(Around<No>),
}
impl<T: ?Sized> !Kept for *const T {}
impl<T: Shared + ?Sized> Kept for &T {}
impl !Shared for u16 {}

trait Named {
    fn name(&self) {}
}
impl Named for No {}
impl Named for u8 {}
fn hidden() -> impl Named {
    No
}
fn hidden_number() -> impl Named {
    1u8
}

fn keep<T: Kept>(_: T) {}
fn keep_any<T>(t: T) {
    keep(t);
}
fn keep_some<T: Kept>(t: T) {
    keep(Around((t, 1)));
}

fn main() {
    keep(1);
    keep(List { next: None });
    keep((Around(1), "text", [1; 3], main as fn()));
    keep(Given(No, 1));
    keep(hidden_number());
    keep(&1u32);
    let number = 1;
    keep(|| number);
    keep_some(1);

    keep(No);
    keep(Part { a: 1, b: No });
    keep((1, Around(No)));
    keep(Either::A(1));
    keep(Given(No, No));
    keep(hidden());
    keep(&1u16);
    keep(&number as *const i32);
}

fn keep_closure() {
    let no = No;
    keep(move || {
        let _taken = no;
    });
}
