/* what a generic's body may do with a T is what its bounds say, whatever
   type T is there */
use std::ops::Add;

trait A {
    fn name(&self) -> i32;
}
trait B {
    fn name(self) -> i32;
}
struct S(i32);
impl A for S {
    fn name(&self) -> i32 {
        1
    }
}
impl B for S {
    fn name(self) -> i32 {
        2
    }
}
impl B for &S {
    fn name(self) -> i32 {
        3
    }
}
impl S {
    fn own(&self) -> i32 {
        10
    }
}

fn same<T: ?Sized>(x: &T) -> &T {
    x
}
fn by_reference<T: A>(x: T) -> i32 {
    x.name() + same(&x).name() * 10
}
fn by_value<T: B>(x: T) -> i32 {
    x.name()
}
fn of_mutable<T: A>(x: &mut T, y: T) -> i32 {
    let before = std::mem::replace(x, y);
    before.name() + (&mut *x).name()
}
struct R<'a, U> {
    r: &'a U,
}
fn in_struct<T: A>(x: T) -> i32 {
    let r = R { r: &x };
    r.r.name()
}

trait Own {
    fn own(&self) -> i32;
}
impl Own for S {
    fn own(&self) -> i32 {
        20
    }
}
fn own<T: Own>(x: &T) -> i32 {
    x.own()
}

/* a type's own function comes before a trait's, for &S(0) too */
struct Both;
impl Both {
    fn name(&self) -> i32 {
        1
    }
}
impl B for &Both {
    fn name(self) -> i32 {
        2
    }
}

/* no bound: a reference's own clone */
fn cloned<T>(x: &T) -> &T {
    x.clone()
}

/* an associated type's bounds, and what a bound says one is */
trait Source {
    type Item: A;
    const N: i32 = 4;
    fn get(&self) -> Self::Item;
}
struct Many;
impl Source for Many {
    type Item = S;
    fn get(&self) -> S {
        S(7)
    }
}
fn item<T: Source>(x: &T) -> i32 {
    x.get().name() + T::N
}
fn number<T: Source<Item = S>>(x: &T) -> i32 {
    x.get().0
}
fn twice<T: Add<Output = T> + Copy>(x: T) -> T {
    x + x + x
}
trait Scaled: Add<i32, Output = i32> + Copy {
    fn scaled(self) -> i32 {
        (self + 1) * 10
    }
}
impl Scaled for i32 {}

/* T: A by a blanket impl, of what has only B */
trait Named {
    fn shown(&self) -> i32;
}
impl<T: A> Named for T {
    fn shown(&self) -> i32 {
        self.name() + 100
    }
}
fn blanket<T: A>(x: T) -> i32 {
    x.shown()
}

fn call<F: Fn(i32, i32) -> i32>(f: F, by: &F) -> i32 {
    f(1, 2) * 10 + by(3, 4)
}
fn sum(a: i32, b: i32) -> i32 {
    a + b
}

fn next<I: Iterator>(mut i: I) -> Option<I::Item> {
    i.next()
}
fn total<I: Iterator<Item = i32>>(i: I) -> i32 {
    let mut sum = 0;
    for x in i {
        sum += x;
    }
    sum
}

/* constants of code that is not reached */
trait Size {
    const N: u32;
    const PER: u32 = if Self::N > 0 { 100 / Self::N } else { 7 };
    const SOME: bool = Self::N != 0 && 100 / Self::N > 3;
    const KIND: u32 = match Self::N {
        0 => 1,
        n => 60 / n,
    };
}
struct Zero;
struct Five;
impl Size for Zero {
    const N: u32 = 0;
}
impl Size for Five {
    const N: u32 = 5;
}

fn main() {
    println!("{} {}", (&Both).name(), by_value(&Both));
    println!("{} {}", by_reference(S(0)), by_value(S(0)));
    println!("{} {}", of_mutable(&mut S(0), S(1)), in_struct(S(0)));
    println!("{} {} {}", S(0).own(), own(&S(0)), by_value(&S(0)));
    println!("{} {}", cloned(&5), cloned(&S(6)).0);
    println!("{} {}", item(&Many), number(&Many));
    println!("{} {} {}", twice(2), twice(1.5), 4.scaled());
    println!("{} {}", blanket(S(0)), S(0).shown());
    println!("{}", call(sum, &sum));
    println!("{:?} {}", next(3..5), total(1..5));
    println!("{} {} {}", Zero::PER, Zero::SOME, Zero::KIND);
    println!("{} {} {}", Five::PER, Five::SOME, Five::KIND);
}
