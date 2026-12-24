// constants and types that more than one trait has

mod hidden {
    pub struct A;
    pub trait T {
        const N: u32;
    }
    impl T for A {
        const N: u32 = 3;
    }
}

trait P {
    const N: usize;
    type O;
}
trait Q {
    const N: usize;
    type O;
}
struct A;
impl P for A {
    const N: usize = 1;
    type O = i32;
}
impl Q for A {
    const N: usize = 2;
    type O = u8;
}
trait R<T> {
    const M: usize;
}
impl R<i32> for A {
    const M: usize = 2;
}
impl R<u8> for A {
    const M: usize = 3;
}

fn constant<T: P + Q>() -> usize {
    T::N
}
trait Typed<A> {
    type O;
}
impl Typed<u8> for A {
    type O = u8;
}
impl Typed<u16> for A {
    type O = u8;
}
fn typed<T: Typed<u8> + Typed<u16>>(_: T::O) {}
fn named<T: P + Q>(_: T::O) {}

fn first() {
    constant::<A>();
}
fn main() {
    first();
    named::<A>(1);
    typed::<A>(1);
    println!("{}", A::N);
    println!("{}", hidden::A::N);
    let x = [0u8; A::M];
    let y = [0u8; <A as R<_>>::M];
    let z = [0u8; <_ as P>::N];
}
