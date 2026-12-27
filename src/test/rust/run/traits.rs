// generic traits, <T as Trait>, associated constants, ?Sized, where clauses

use std::fmt::Debug;
use std::ops::{Add, AddAssign, BitOr, Mul, Neg, Not, Shl, Sub};

/* ---- a trait of several types ---- */

trait Convert<T> {
    fn convert(&self) -> T;
}

struct Celsius(f64);

impl Convert<f64> for Celsius {
    fn convert(&self) -> f64 {
        self.0
    }
}
impl Convert<i32> for Celsius {
    fn convert(&self) -> i32 {
        self.0 as i32
    }
}
impl Convert<&'static str> for Celsius {
    fn convert(&self) -> &'static str {
        if self.0 > 0.0 { "above" } else { "below" }
    }
}

fn converted<T, C: Convert<T>>(c: &C) -> T {
    c.convert()
}

fn both<C>(c: &C) -> (i32, f64)
where
    C: Convert<i32> + Convert<f64>,
{
    (c.convert(), <C as Convert<f64>>::convert(c))
}

fn conversions() {
    let c = Celsius(21.5);
    let a: f64 = c.convert();
    let b: i32 = c.convert();
    println!("{} {} {}", a, b, Convert::<&str>::convert(&c));
    println!("{} {}", <Celsius as Convert<i32>>::convert(&c) + 1, converted::<f64, _>(&c));
    let word: &str = converted(&Celsius(-3.0));
    println!("{} {:?}", word, both(&c));
}

/* ---- operators with another right side ---- */

#[derive(Debug, Clone, Copy, PartialEq)]
struct V2 {
    x: f64,
    y: f64,
}

impl Add for V2 {
    type Output = V2;
    fn add(self, o: V2) -> V2 {
        V2 { x: self.x + o.x, y: self.y + o.y }
    }
}
impl Add<f64> for V2 {
    type Output = V2;
    fn add(self, o: f64) -> V2 {
        V2 { x: self.x + o, y: self.y + o }
    }
}
impl Mul<f64> for V2 {
    type Output = V2;
    fn mul(self, k: f64) -> V2 {
        V2 { x: self.x * k, y: self.y * k }
    }
}
impl Mul<V2> for f64 {
    type Output = V2;
    fn mul(self, v: V2) -> V2 {
        v * self
    }
}
impl Mul for V2 {
    type Output = f64;
    fn mul(self, o: V2) -> f64 {
        self.x * o.x + self.y * o.y
    }
}
impl<'a> Sub<&'a V2> for &'a V2 {
    type Output = V2;
    fn sub(self, o: &V2) -> V2 {
        V2 { x: self.x - o.x, y: self.y - o.y }
    }
}
impl Neg for V2 {
    type Output = V2;
    fn neg(self) -> V2 {
        V2 { x: -self.x, y: -self.y }
    }
}
impl AddAssign<f64> for V2 {
    fn add_assign(&mut self, k: f64) {
        self.x += k;
        self.y += k;
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
struct Flags(u8);

impl BitOr for Flags {
    type Output = Flags;
    fn bitor(self, o: Flags) -> Flags {
        Flags(self.0 | o.0)
    }
}
impl Shl<u32> for Flags {
    type Output = u8;
    fn shl(self, n: u32) -> u8 {
        self.0 << n
    }
}
impl Not for Flags {
    type Output = Flags;
    fn not(self) -> Flags {
        Flags(!self.0)
    }
}

fn sum_of<T>(items: &[T]) -> T
where
    T: Default + Copy + Add<Output = T>,
{
    let mut sum = T::default();
    for &i in items {
        sum = sum + i;
    }
    sum
}

fn scaled<T: Mul<K, Output = R>, K, R>(v: T, k: K) -> R {
    v * k
}

fn operators() {
    let v = V2 { x: 1.0, y: 2.0 };
    let w = V2 { x: 3.0, y: 5.0 };
    println!("{:?} {:?} {:?}", v + w, v + 1.0, v * 2.0);
    println!("{:?} {} {:?} {:?}", 2.0 * v, v * w, &w - &v, -v);
    let mut u = v;
    u += 0.5;
    println!("{:?} {:?}", u, scaled(u, 4.0));
    println!("{} {:?}", scaled(v, w), scaled(3.0, v));
    println!("{:?} {} {:?}", Flags(1) | Flags(4), Flags(3) << 2, !Flags(0xf0));
    println!("{} {}", sum_of(&[1, 2, 3]), sum_of(&[0.5, 0.25]));
}

/* ---- comparison with another type ---- */

struct Meters(i32);
struct Feet(i32);

impl PartialEq<Feet> for Meters {
    fn eq(&self, o: &Feet) -> bool {
        self.0 * 3 == o.0
    }
}
impl PartialEq<i32> for Meters {
    fn eq(&self, o: &i32) -> bool {
        self.0 == *o
    }
}
impl PartialOrd<i32> for Meters {
    fn partial_cmp(&self, o: &i32) -> Option<std::cmp::Ordering> {
        self.0.partial_cmp(o)
    }
}

fn comparisons() {
    let m = Meters(4);
    println!("{} {} {}", m == Feet(12), m != Feet(12), m == 4);
    println!("{} {} {} {}", m < 5, m <= 3, m > 3, m >= 5);
}

/* ---- associated constants ---- */

trait Shape {
    const SIDES: u32;
    const NAME: &'static str = "shape";
    const TWICE: u32 = Self::SIDES * 2;
    fn describe(&self) -> u32 {
        Self::SIDES + 100
    }
}

struct Triangle;
struct Square;
struct Wrapped<T>(T);

impl Shape for Triangle {
    const SIDES: u32 = 3;
}
impl Shape for Square {
    const SIDES: u32 = Triangle::SIDES + 1;
    const NAME: &'static str = "square";
    const TWICE: u32 = 80;
}
impl<T: Shape> Shape for Wrapped<T> {
    const SIDES: u32 = T::SIDES * 10;
}

impl Square {
    pub const SIZE: usize = 4;
    const ORIGIN: V2 = V2 { x: 0.5, y: 1.5 };
    const TABLE: [i32; Self::SIZE] = [1, 2, 4, 8];
}

struct Limits<T>(T);
impl<T> Limits<T> {
    const BYTES: usize = std::mem::size_of::<T>();
    const LIMIT: Option<u8> = Some(7);
}

fn sides<S: Shape>(_: &S) -> (u32, u32, &'static str) {
    (S::SIDES, <S as Shape>::TWICE, S::NAME)
}

static SIZES: [u32; Square::SIZE] = [Triangle::SIDES, Square::SIDES, <Triangle as Shape>::TWICE, 0];

fn constants() {
    println!("{:?} {:?}", sides(&Triangle), sides(&Square));
    println!("{:?} {}", sides(&Wrapped(Wrapped(Triangle))), Wrapped(Square).describe());
    println!("{:?} {:?} {}", Square::ORIGIN, Square::TABLE, Square::TABLE[2]);
    println!("{} {} {:?}", Limits::<u16>::BYTES, Limits::<[u64; 3]>::BYTES, Limits::<i32>::LIMIT);
    println!("{:?}", SIZES);
    for n in [3u32, 4, u32::MAX, 9] {
        let what = match n {
            Triangle::SIDES => "three",
            <Square as Shape>::SIDES => "four",
            u32::MAX => "most",
            _ => "other",
        };
        println!("{}", what);
    }
}

/* ---- associated types ---- */

trait Container {
    type Item;
    fn first(&self) -> Self::Item;
}
trait Keyed: Container {
    type Key;
    fn key(&self) -> <Self as Keyed>::Key;
}
struct Pair<A, B>(A, B);
impl<A: Copy, B> Container for Pair<A, B> {
    type Item = A;
    fn first(&self) -> A {
        self.0
    }
}
impl<A: Copy, B: Copy> Keyed for Pair<A, B> {
    type Key = B;
    fn key(&self) -> B {
        self.1
    }
}
fn taken<C: Keyed>(c: &C) -> (<C as Container>::Item, C::Key)
where
    C::Item: Debug,
    <C as Keyed>::Key: Copy,
{
    println!("{:?}", c.first());
    (c.first(), c.key())
}
fn integers<C: Container<Item = i32>>(c: C) -> i32 {
    c.first() + 1
}

/* ---- ?Sized ---- */

trait Length {
    fn length(&self) -> usize;
}
impl Length for str {
    fn length(&self) -> usize {
        self.len()
    }
}
impl<T> Length for [T] {
    fn length(&self) -> usize {
        self.len()
    }
}
fn length_of<T: ?Sized + Length>(t: &T) -> usize {
    t.length()
}
fn shown<T>(t: &T) -> usize
where
    T: Length + ?Sized,
{
    <T as Length>::length(t) * 2
}

/* ---- supertraits with arguments, impls for references ---- */

trait Source<T> {
    fn get(&self) -> T;
}
trait Doubled: Source<i32> {
    fn doubled(&self) -> i32 {
        self.get() * 2
    }
}
struct Seven;
impl Source<i32> for Seven {
    fn get(&self) -> i32 {
        7
    }
}
impl Doubled for Seven {}
impl<T, S: Source<T>> Source<T> for &S {
    fn get(&self) -> T {
        (**self).get()
    }
}
fn got<T, S: Source<T>>(s: S) -> T {
    s.get()
}

/* ---- Into, by a blanket impl ---- */

trait Make<T> {
    fn make(from: T) -> Self;
}
trait To<T> {
    fn to(self) -> T;
}
impl<T, U: Make<T>> To<U> for T {
    fn to(self) -> U {
        U::make(self)
    }
}
impl Make<i32> for Flags {
    fn make(from: i32) -> Flags {
        Flags(from as u8)
    }
}
impl Make<Flags> for i64 {
    fn make(from: Flags) -> i64 {
        from.0 as i64
    }
}

fn main() {
    conversions();
    operators();
    comparisons();
    constants();
    println!("{:?} {}", taken(&Pair(1, 'x')), integers(Pair(41, ())));
    println!("{} {} {}", length_of("four"), length_of(&[1, 2, 3][..]), shown("ab"));
    println!("{} {} {}", Seven.doubled(), got(Seven), got(&&Seven));
    let f: Flags = 9.to();
    let n: i64 = f.to();
    println!("{:?} {}", f, n);
}
