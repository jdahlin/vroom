/* supertrait_item_shadowing: of items of one name, that of the trait which has
   all the others above it */
#![feature(supertrait_item_shadowing)]

trait A {
    const N: i32 = 1;
    fn hello(&self) -> i32 { 1 }
}
trait B {
    fn hello(&self) -> i32 { 2 }
}
trait C: A + B {
    const N: i32 = 3;
    fn hello(&self) -> i32 { 3 }
}
trait D: C {
    fn hello(&self) -> i32 { 4 }
}
impl A for u8 {}
impl B for u8 {}
impl C for u8 {}
impl D for u8 {}
impl A for u16 {}
impl B for u16 {}
impl C for u16 {}

fn bounded<T: C>(t: T) -> i32 {
    t.hello()
}

fn main() {
    assert!(1u8.hello() == 4);
    assert!(1u16.hello() == 3);
    assert!(bounded(1u8) == 3);
    assert!(<u8>::N == 3);
}
