// types that only the bounds, projections and impls of traits decide

use std::fmt::{self, Debug, Display};
use std::ops::*;

trait Monoid {
    const ZERO: Self;
    fn op(self, o: Self) -> Self;
}
impl Monoid for i32 {
    const ZERO: i32 = 0;
    fn op(self, o: i32) -> i32 {
        self + o
    }
}
impl Monoid for (i32, bool) {
    const ZERO: Self = (1, true);
    fn op(self, o: Self) -> Self {
        (self.0 * o.0, self.1 && o.1)
    }
}
fn fold<M: Monoid + Copy>(xs: &[M]) -> M {
    let mut a = M::ZERO;
    for x in xs {
        a = a.op(*x);
    }
    a
}
#[derive(Debug, Clone, Copy, PartialEq)]
struct M<T: Copy>(T, T);
impl<T: Copy + Mul<Output = T> + Add<Output = T>> Mul for M<T> {
    type Output = T;
    fn mul(self, o: Self) -> T {
        self.0 * o.0 + self.1 * o.1
    }
}
impl<T: Copy + AddAssign> AddAssign for M<T> {
    fn add_assign(&mut self, o: Self) {
        self.0 += o.0;
        self.1 += o.1;
    }
}
impl<T: Copy + Neg<Output = T>> Neg for M<T> {
    type Output = M<T>;
    fn neg(self) -> M<T> {
        M(-self.0, -self.1)
    }
}
trait Visitor {
    type Out;
    fn num(&mut self, n: i64) -> Self::Out;
    fn add(&mut self, a: Self::Out, b: Self::Out) -> Self::Out;
}
enum Ex<'a> {
    N(i64),
    A(&'a Ex<'a>, &'a Ex<'a>),
}
impl<'a> Ex<'a> {
    fn visit<V: Visitor>(&self, v: &mut V) -> V::Out {
        match self {
            Ex::N(n) => v.num(*n),
            Ex::A(a, b) => {
                let x = a.visit(v);
                let y = b.visit(v);
                v.add(x, y)
            }
        }
    }
}
struct Eval;
struct Depth(u32);
impl Visitor for Eval {
    type Out = i64;
    fn num(&mut self, n: i64) -> i64 {
        n
    }
    fn add(&mut self, a: i64, b: i64) -> i64 {
        a + b
    }
}
impl Visitor for Depth {
    type Out = u32;
    fn num(&mut self, _: i64) -> u32 {
        self.0 += 1;
        1
    }
    fn add(&mut self, a: u32, b: u32) -> u32 {
        1 + if a > b { a } else { b }
    }
}
struct Show<T>(T);
impl<T: Display + ?Sized> Display for Show<&T> {
    fn fmt(&self, f: &mut fmt::Formatter) -> fmt::Result {
        write!(f, "<{}>", self.0)
    }
}
trait Bits {
    const BITS: u32;
    const MASK: u64 = (1u64 << Self::BITS) - 1;
}
struct B8;
struct B12;
impl Bits for B8 {
    const BITS: u32 = 8;
}
impl Bits for B12 {
    const BITS: u32 = 12;
    const MASK: u64 = 0xfff0;
}
struct Field<B>(u64, B);
impl<B: Bits> Field<B> {
    const SHIFT: u32 = B::BITS / 2;
    fn get(&self) -> u64 {
        (self.0 & B::MASK) >> Self::SHIFT
    }
}
fn apply<A, R>(f: fn(A) -> R, a: A) -> R {
    f(a)
}
trait Op<Rhs = Self> {
    type R;
    fn go(self, r: Rhs) -> Self::R;
}
impl Op for u8 {
    type R = u16;
    fn go(self, r: u8) -> u16 {
        self as u16 * r as u16
    }
}
impl Op<u16> for u8 {
    type R = u32;
    fn go(self, r: u16) -> u32 {
        self as u32 + r as u32
    }
}
fn go<L: Op<R1>, R1>(l: L, r: R1) -> L::R {
    l.go(r)
}
fn dbg<T: Debug + ?Sized>(t: &T) {
    println!("{:?}", t)
}
fn max_of<T: PartialOrd + Copy>(xs: &[T]) -> Option<T> {
    let mut it = None;
    for &x in xs {
        it = match it {
            None => Some(x),
            Some(m) if x > m => Some(x),
            other => other,
        };
    }
    it
}
fn main() {
    println!("{} {:?}", fold(&[1, 2, 3]), fold(&[(2, true), (5, false)]));
    let mut m = M(1.5, 2.0);
    m += M(0.5, 1.0);
    println!("{:?} {} {:?} {}", m, m * m, -m, M(2, 3) * M(4, 5));
    let e = Ex::A(&Ex::N(3), &Ex::A(&Ex::N(4), &Ex::N(5)));
    let mut d = Depth(0);
    println!("{} {} {}", e.visit(&mut Eval), e.visit(&mut d), d.0);
    println!("{} {}", Show("x"), Show(&3));
    println!("{} {}", Field(0xabcd, B8).get(), Field(0xabcd, B12).get());
    println!("{} {} {}", 9u8.go(9u8), go(3u8, 500u16), go(3u8, 100u8));
    dbg("s");
    dbg(&[1, 2][..]);
    dbg(&max_of(&[1.5, 3.5, 2.0]));
    println!("{:?}", max_of::<char>(&[]));
    println!("{}", apply(<i32 as Neg>::neg, 4) + apply(i32::abs, -4));
    println!("{}", [1, 2] == [1, 2] && "a" < "b" && (1, 2.0) != (1, 3.0));
    println!("{:?}", 1.cmp(&2).then(3.cmp(&3)).reverse());
    let mut x = 5u8;
    x <<= 1;
    x |= 1;
    x ^= 3;
    println!("{} {}", x, &x + 1);
    let big: u64 = 7;
    println!("{}", big.pow(2) >> 3u8);
}
