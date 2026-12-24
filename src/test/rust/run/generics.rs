// generics, traits with default methods and associated types, operators

use std::cmp::Ordering;
use std::ops::{Add, AddAssign, Mul, Neg};

#[derive(Debug, Clone, Copy, PartialEq)]
struct Vector<T> {
    x: T,
    y: T,
}
impl<T: Add<Output = T>> Add for Vector<T> {
    type Output = Vector<T>;
    fn add(self, b: Self) -> Self::Output {
        Vector { x: self.x + b.x, y: self.y + b.y }
    }
}
impl Mul for Vector<f64> {
    type Output = f64;
    fn mul(self, b: Self) -> f64 {
        self.x * b.x + self.y * b.y
    }
}
impl Neg for Vector<i32> {
    type Output = Self;
    fn neg(self) -> Self {
        Self { x: -self.x, y: -self.y }
    }
}
impl AddAssign for Vector<i32> {
    fn add_assign(&mut self, b: Self) {
        self.x += b.x;
        self.y += b.y;
    }
}

trait Shape {
    fn area(&self) -> f64;
    fn name(&self) -> &'static str {
        "shape"
    }
    fn describe(&self) {
        println!("{} of {:.2}", self.name(), self.area());
    }
}
struct Square(f64);
struct Circle {
    radius: f64,
}
impl Shape for Square {
    fn area(&self) -> f64 {
        self.0 * self.0
    }
    fn name(&self) -> &'static str {
        "square"
    }
}
impl Shape for Circle {
    fn area(&self) -> f64 {
        std::f64::consts::PI * self.radius * self.radius
    }
}
fn larger<A: Shape, B: Shape>(a: &A, b: &B) -> bool {
    a.area() > b.area()
}

fn largest<T>(items: &[T]) -> Option<&T>
where
    T: PartialOrd,
{
    let mut best = items.first()?;
    for item in items {
        if item > best {
            best = item;
        }
    }
    Some(best)
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
struct Version(u8, u8);
impl PartialOrd for Version {
    fn partial_cmp(&self, other: &Self) -> Option<Ordering> {
        Some(self.cmp(other))
    }
}
impl Ord for Version {
    fn cmp(&self, other: &Self) -> Ordering {
        self.0.cmp(&other.0).then(self.1.cmp(&other.1))
    }
}

struct Stack<T> {
    items: [Option<T>; 4],
    count: usize,
}
impl<T: Copy> Stack<T> {
    fn new() -> Self {
        Stack { items: [None; 4], count: 0 }
    }
    fn push(&mut self, item: T) -> Result<(), T> {
        if self.count == self.items.len() {
            return Err(item);
        }
        self.items[self.count] = Some(item);
        self.count += 1;
        Ok(())
    }
    fn pop(&mut self) -> Option<T> {
        if self.count == 0 {
            return None;
        }
        self.count -= 1;
        self.items[self.count].take()
    }
}

struct Fibonacci {
    a: u32,
    b: u32,
}
impl Iterator for Fibonacci {
    type Item = u32;
    fn next(&mut self) -> Option<Self::Item> {
        let next = self.a;
        self.a = self.b;
        self.b += next;
        Some(next)
    }
}
fn total<I: Iterator<Item = u32>>(items: I) -> u32 {
    let mut sum = 0;
    for x in items {
        sum += x;
    }
    sum
}

fn identity<T>(x: T) -> T {
    x
}

trait Zero {
    fn zero() -> Self;
}
impl Zero for i32 {
    fn zero() -> Self {
        0
    }
}
impl Zero for f64 {
    fn zero() -> Self {
        0.0
    }
}
fn sum<T: Zero + AddAssign + Copy>(items: &[T]) -> T {
    let mut made = T::zero();
    for &x in items {
        made += x;
    }
    made
}

fn main() {
    let v = Vector { x: 1, y: 2 } + Vector { x: 10, y: 20 };
    let mut w = -v;
    w += Vector { x: 1, y: 1 };
    println!("{:?} {:?} {}", v, w, v == w);
    println!("{}", Vector { x: 1.5, y: 2.0 } * Vector { x: 2.0, y: 0.5 });
    Square(1.5).describe();
    Circle { radius: 1.0 }.describe();
    println!("{}", larger(&Square(2.0), &Circle { radius: 1.0 }));
    println!("{:?} {:?}", largest(&[3, 9, 2]), largest(&[1.5, 0.5]));
    println!("{:?} {:?}", largest(&["b", "c", "a"]), largest::<i32>(&[]));
    println!("{:?} {}", largest(&[Version(1, 2), Version(1, 10), Version(0, 99)]), Version(1, 0) < Version(1, 1));
    println!("{:?}", Version(2, 0).max(Version(1, 9)));
    let mut stack = Stack::new();
    for i in 0..5 {
        if let Err(x) = stack.push(i * i) {
            println!("full at {x}");
        }
    }
    while let Some(x) = stack.pop() {
        print!("{x} ");
    }
    println!();
    println!("{}", total(Fibonacci { a: 0, b: 1 }.take(10)));
    for (i, x) in (Fibonacci { a: 1, b: 1 }).skip(3).enumerate().take(3) {
        print!("{i}:{x} ");
    }
    println!();
    println!("{} {} {}", identity(5), identity("s"), identity::<u8>(7));
    println!("{} {}", sum(&[1, 2, 3]), sum(&[0.5, 0.25]));
}
