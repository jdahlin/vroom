/* `impl Trait` (reference.types.impl-trait) */
use std::fmt::Debug;

trait Shape {
    fn area(&self) -> f64;
    fn twice(&self) -> f64 {
        self.area() * 2.0
    }
}
#[derive(Clone, Copy, Debug, PartialEq)]
struct Square(f64);
impl Shape for Square {
    fn area(&self) -> f64 {
        self.0 * self.0
    }
}
fn square(side: f64) -> impl Shape + Copy + Debug {
    Square(side)
}
fn describe(s: &(impl Shape + Debug)) {
    println!("{:?} {}", s, s.area());
}
struct Count {
    at: u32,
    end: u32,
}
impl Iterator for Count {
    type Item = u32;
    fn next(&mut self) -> Option<u32> {
        if self.at == self.end {
            return None;
        }
        self.at += 1;
        Some(self.at)
    }
}
fn count(end: u32) -> impl Iterator<Item = u32> {
    Count { at: 0, end }
}
struct Map<I, F> {
    from: I,
    f: F,
}
impl<B, I: Iterator, F: FnMut(I::Item) -> B> Iterator for Map<I, F> {
    type Item = B;
    fn next(&mut self) -> Option<B> {
        match self.from.next() {
            Some(x) => Some((self.f)(x)),
            None => None,
        }
    }
}
fn map<I: Iterator, B, F: FnMut(I::Item) -> B>(from: I, f: F) -> Map<I, F> {
    Map { from, f }
}
fn squares(end: u32) -> impl Iterator<Item = u64> {
    map(count(end), |x| x as u64 * x as u64)
}
fn labelled<'a>(name: &'a str, end: u32) -> impl Iterator<Item = (&'a str, u32)> + 'a {
    map(count(end), move |x| (name, x))
}
fn sum(items: impl Iterator<Item = u64>) -> u64 {
    let mut total = 0;
    for i in items {
        total += i;
    }
    total
}
/* its own type is needed by its body */
fn depth(n: u32) -> impl Debug + Copy {
    if n > 0 {
        let inner = depth(n - 1);
        println!("in {:?}", inner);
    }
    n * 2
}
fn both() -> (impl Fn(i32) -> i32, impl Shape) {
    (|x| x + 1, Square(3.0))
}
fn maybe(yes: bool) -> Option<impl Fn() -> &'static str> {
    if yes {
        Some(|| "called")
    } else {
        None
    }
}
struct Table {
    rows: [i32; 4],
}
impl Table {
    fn over(&self, limit: i32) -> impl Fn(i32) -> bool + '_ {
        move |x| x > limit + self.rows[0]
    }
    fn each(&self, mut f: impl FnMut(usize, &i32)) {
        for i in 0..self.rows.len() {
            f(i, &self.rows[i]);
        }
    }
}
/* as core's iterators have it: a fold through a closure made of others */
fn try_fold<B>(end: u32, init: B, mut f: impl FnMut(B, u32) -> Option<B>) -> Option<B> {
    let mut acc = init;
    for i in count(end) {
        acc = f(acc, i)?;
    }
    Some(acc)
}
fn mapping<T, B, A>(
    mut f: impl FnMut(T) -> B,
    mut g: impl FnMut(A, B) -> A,
) -> impl FnMut(A, T) -> A {
    move |acc, x| g(acc, f(x))
}
fn some<A, T>(mut f: impl FnMut(A, T) -> A) -> impl FnMut(A, T) -> Option<A> {
    move |acc, x| Some(f(acc, x))
}
fn generic<T: Copy + Debug>(x: T) -> impl Fn() -> (T, T) {
    move || (x, x)
}

fn main() {
    let s = square(1.5);
    let copy = s;
    println!("{} {}", s.area(), copy.twice());
    describe(&s);
    describe(&Square(2.0));
    for i in count(3) {
        print!("{} ", i);
    }
    println!();
    println!("{}", sum(squares(4)));
    for (name, i) in labelled("n", 2) {
        println!("{}{}", name, i);
    }
    println!("{:?}", depth(2));
    let (f, shape) = both();
    println!("{} {}", f(1), shape.area());
    if let Some(f) = maybe(true) {
        println!("{}", f());
    }
    println!("{}", maybe(false).is_none());
    let t = Table { rows: [5, 6, 7, 8] };
    println!("{} {}", t.over(1)(6), t.over(1)(7));
    let mut n = 0;
    t.each(|i, x| n += i as i32 * x);
    println!("{}", n);
    println!("{:?}", try_fold(5, 0, |a, x| if x < 9 { Some(a + x) } else { None }));
    println!("{:?}", try_fold(5, 0, some(mapping(|x| x * 10, |a: u32, b| a + b))));
    println!("{:?} {:?}", generic(1u8)(), generic("s")());
}
