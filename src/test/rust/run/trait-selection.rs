// which item of which impl is meant, where a type has more than one

use std::ops::AddAssign;

/* in a trait Self::N is the trait's, whatever else the type has */
trait Bits {
    const BITS: u32;
    const MASK: u64 = (1u64 << Self::BITS) - 1;
    const TWICE: u64 = Self::MASK * 2;
    fn own() -> u32 {
        Self::BITS
    }
}
trait Wide: Bits {
    const ALL: u64 = Self::MASK + Self::BITS as u64;
}
impl Bits for u8 {
    const BITS: u32 = 4;
}
impl Wide for u8 {}
struct Pair<A, B>(A, B);
impl<A: Bits, B: Bits> Bits for Pair<A, B> {
    const BITS: u32 = A::BITS + B::BITS;
}
fn masks<T: Wide>() -> (u64, u64, u64, u32) {
    (T::MASK, T::TWICE, T::ALL, T::BITS)
}

/* != calls a type's own ne */
struct Never(i32);
impl PartialEq for Never {
    fn eq(&self, other: &Never) -> bool {
        self.0 == other.0
    }
    fn ne(&self, _: &Never) -> bool {
        println!("ne");
        true
    }
}
fn differ<T: PartialEq>(a: T, b: T) -> bool {
    a != b
}
#[derive(PartialEq)]
struct Derived(i32, &'static str);

/* a literal inside many types, any of which might have the trait by it */
struct W<T>(T);
trait Depth {
    fn depth(&self) -> i32;
}
impl Depth for i32 {
    fn depth(&self) -> i32 {
        0
    }
}
impl Depth for u8 {
    fn depth(&self) -> i32 {
        100
    }
}
impl<T: Depth> Depth for W<T> {
    fn depth(&self) -> i32 {
        self.0.depth() + 1
    }
}
fn depth<T: Depth>(x: T) -> i32 {
    x.depth()
}

/* a number on the left of an assigning operator */
struct Metres(i32);
impl AddAssign<Metres> for i32 {
    fn add_assign(&mut self, m: Metres) {
        *self += m.0;
    }
}

/* ... nor another trait's, in a constant of a constant, a length, a pattern */
trait Counted {
    const N: u32;
    const D: u32 = Self::N * 10;
    const L: [u8; 3] = [Self::N as u8; 3];
    const Z: i32;
    const Y: i32 = Self::Z - 1;
    const MAX: i32 = 5;
    const V: i32 = Self::MAX - 1;
}
trait Decoy {
    const N: u32 = 77;
    const Z: i32 = 70;
    const MAX: i32 = 71;
}
struct One;
impl One {
    const N: u32 = 99;
}
impl Counted for One {
    const N: u32 = 1;
    const Z: i32 = 8;
}
impl Counted for i32 {
    const N: u32 = 2;
    const Z: i32 = 9;
}
impl<T> Decoy for T {}
struct Of<T>(T);
impl<T: Counted> Of<T> {
    const Q: u32 = T::N + 5;
    const R: u32 = Self::Q + 1;
    const X: i32 = T::MAX + T::V;
    const A: usize = [0u8; 3].len();
    fn m(x: u32) -> i32 {
        if x == Self::Q {
            1
        } else if x == Self::R {
            2
        } else {
            3
        }
    }
}
fn lengths() -> usize {
    let a = [0u8; <One as Counted>::D as usize];
    let b = [0u8; Of::<One>::Q as usize];
    a.len() * 100 + b.len()
}
const BOTH: u32 = <One as Counted>::D + Of::<i32>::Q;
static LAST: u32 = Of::<One>::R;
fn constants() {
    println!("{} {} {}", <One as Counted>::D, Of::<One>::Q, Of::<One>::R);
    println!(
        "{} {} {}",
        <i32 as Counted>::V,
        <i32 as Counted>::Y,
        Of::<i32>::X
    );
    println!("{:?} {} {} {}", <One as Counted>::L, lengths(), BOTH, LAST);
    println!(
        "{} {} {}",
        Of::<One>::m(6),
        Of::<One>::m(7),
        Of::<One>::m(104)
    );
    match 10u32 {
        <One as Counted>::D => println!("ten"),
        _ => println!("other"),
    }
}

fn main() {
    constants();
    println!("{} {:?} {}", <u8 as Bits>::MASK, masks::<u8>(), u8::BITS);
    println!("{} {}", <u8 as Bits>::own(), Pair::<u8, u8>::MASK);
    let row = [0u8; <u8 as Bits>::MASK as usize];
    println!("{}", row.len());

    println!("{}", Never(1) != Never(1));
    println!("{}", &Never(1) != &Never(1));
    println!("{}", differ(Never(1), Never(1)));
    println!("{} {}", Never(1) == Never(1), differ(1, 1));
    println!("{}", (1, Never(1)) != (1, Never(1)));
    println!("{}", differ((2, Never(1)), (1, Never(1))));
    println!("{}", Derived(1, "a") != Derived(1, "a"));
    println!("{} {}", (1, "a") != (1, "b"), [1, 2] != [1, 2]);
    println!("{} {}", 1.5 != 1.5, f64::NAN != f64::NAN);

    println!(
        "{}",
        depth(W(W(W(W(W(W(W(W(W(W(W(W(W(W(W(W(W(W(W(W(
            W(W(W(W(W(1)))))
        )))))))))))))))))))))
    );

    let mut length = 1;
    length += Metres(4);
    length += 1;
    println!("{}", length);

    let bytes = [1u8, 2, 3];
    let p: *const [u8] = &bytes;
    println!("{}", unsafe { (&*p).len() });
}
