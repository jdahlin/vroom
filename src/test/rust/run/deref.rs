/* Overloaded dereferences: written, and of a receiver, a field, an index and
   a coercion (reference.expressions.operator-expr.deref) */
use std::ops::{Deref, DerefMut};

struct Holder<T> {
    inner: T,
    reads: u32,
}
impl<T> Holder<T> {
    fn new(inner: T) -> Holder<T> {
        Holder { inner, reads: 0 }
    }
}
impl<T> Deref for Holder<T> {
    type Target = T;
    fn deref(&self) -> &T {
        &self.inner
    }
}
/* (counts the mutable ones) */
impl<T> DerefMut for Holder<T> {
    fn deref_mut(&mut self) -> &mut T {
        self.reads += 1;
        &mut self.inner
    }
}

pub struct Point {
    pub x: i32,
    pub y: i32,
}
impl Point {
    fn sum(&self) -> i32 {
        self.x + self.y
    }
    fn grow(&mut self) {
        self.x *= 2;
    }
}

fn total(p: &Point) -> i32 {
    p.sum()
}
fn double(p: &mut Point) {
    p.y *= 2;
}
fn length(s: &[i32]) -> usize {
    s.len()
}

struct Text(&'static str);
impl Deref for Text {
    type Target = str;
    fn deref(&self) -> &str {
        self.0
    }
}
fn shown(s: &str) -> usize {
    s.len()
}

fn first<D: Deref<Target = Point>>(d: D) -> i32 {
    d.x + (*d).y
}

mod hidden {
    pub struct Guard {
        x: i32,
        pub of: super::Point,
    }
    impl std::ops::Deref for Guard {
        type Target = super::Point;
        fn deref(&self) -> &super::Point {
            &self.of
        }
    }
    pub fn guard() -> Guard {
        let g = Guard { x: 100, of: super::Point { x: 1, y: 2 } };
        println!("inside {}", g.x);
        g
    }
}

fn main() {
    let mut h = Holder::new(Point { x: 1, y: 2 });
    println!("{} {}", h.x, h.sum());
    h.y = 5;
    h.grow();
    h.x += 1;
    println!("{} {} {}", h.sum(), h.reads, total(&h));
    (*h).x = 9;
    println!("{} {}", (*h).x, h.reads);
    double(&mut h);
    {
        let p: &mut Point = &mut h;
        p.grow();
    }
    println!("{} {} {}", h.x, h.y, h.reads);

    let r = &mut h;
    r.x = 1;
    println!("{} {} {}", r.x, r.reads, total(r));

    let mut a = Holder::new([1, 2, 3]);
    a[1] = 7;
    a[2] += 1;
    println!("{} {} {} {}", a[1], a[2], a.len(), length(&*a));
    println!("{} {}", length(&a[1..]), a.reads);
    for x in a.iter() {
        print!("{} ", x);
    }
    println!();
    a.swap(0, 2);
    println!("{:?} {}", *a, a.reads);

    /* (through two, and references between them) */
    let mut nested = Holder::new(Holder::new(Point { x: 3, y: 4 }));
    println!("{} {} {}", nested.x, (**nested).y, total(&nested));
    nested.y = 0;
    println!("{} {} {}", nested.y, nested.reads, nested.inner.reads);
    let to = Holder::new(&nested);
    println!("{} {} {}", to.x, to.sum(), total(&to));

    let t = Text("four");
    println!("{} {} {}", t.len(), shown(&t), &*t);
    println!("{} {}", first(&Point { x: 5, y: 6 }), first(h));

    /* (a private field does not hide the target's) */
    println!("{}", hidden::guard().x);

    let mut n = Holder::new(5);
    *n += 2;
    let mut more = |by: i32| *n += by;
    more(3);
    more(4);
    let peek = || *n + 1;
    println!("{} {}", peek(), n.reads);
}
