/* #[rustc_comptime]: only what is evaluated by the compiler calls it. */
#![feature(rustc_attrs, const_trait_impl)]

struct Bar;
#[rustc_comptime]
impl Bar {
    fn boo(&self) -> u32 { foo() }
}
#[rustc_comptime]
fn foo() -> u32 { 1 }

const N: u32 = Bar.boo();

const fn bar() {
    foo();
}

#[rustc_comptime]
const fn both() {}

fn main() {
    const { foo() };
    foo();
    Bar.boo();
    let _ = N;
    bar();
}
