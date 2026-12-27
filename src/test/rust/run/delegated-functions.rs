/* reuse a::b as c { ... } (feature fn_delegation) */
#![feature(fn_delegation)]
#![allow(incomplete_features)]

trait Shape {
    const SIDES: u32;
    type Unit;
    fn area(&self) -> i32;
    fn grow(&mut self, by: i32);
    fn unwrap(self) -> i32
    where
        Self: Sized;
    fn sides() -> u32 {
        Self::SIDES
    }
    fn pick<'a, T: Copy, const N: usize>(&self, from: &'a [T; N], at: usize) -> &'a T {
        println!("pick from {}", N);
        &from[at]
    }
    fn apply(&self, f: impl Fn(i32) -> i32) -> i32 {
        f(self.area())
    }
}

struct Square(i32);
impl Square {
    /* the trait's is called, not this */
    #[allow(dead_code)]
    fn area(&self) -> i32 {
        -1
    }
}
impl Shape for Square {
    const SIDES: u32 = 4;
    type Unit = ();
    fn area(&self) -> i32 {
        self.0 * self.0
    }
    fn grow(&mut self, by: i32) {
        self.0 += by;
    }
    fn unwrap(self) -> i32 {
        self.0
    }
}

/* each of its functions, but for one */
struct Named(&'static str, Square);
impl Shape for Named {
    const SIDES: u32 = 5;
    type Unit = ();
    reuse Shape::* { self.1 }
    fn sides() -> u32 {
        Square::sides() + 100
    }
}

/* a whole impl, a block with statements, which has items */
struct Counted(Square);
trait Area {
    fn area(&self) -> i32;
    fn twice(&self) -> i32 {
        2 * self.area()
    }
}
impl Area for Square {
    reuse Shape::area;
}
reuse impl Area for Counted {
    fn next(n: u32) -> u32 {
        n + 1
    }
    println!("{}", next(1));
    &self.0
}

/* generics become the function's own: Self, the trait's, the function's */
trait Pair<'a, A, const N: usize> {
    fn join<B: std::fmt::Display>(&self, a: &'a A, b: B)
    where
        A: std::fmt::Display,
    {
        println!("{}/{}/{}", a, b, N);
    }
}
impl<'a, A, const N: usize> Pair<'a, A, N> for u8 {}
reuse Pair::join;
reuse <u8 as Pair>::join as join_byte;
reuse Pair::<'static, i32, 7>::join::<char> as join_known;
reuse join_byte as again;

/* names that two sets of generics have */
struct Held<T>(T);
impl<T: Copy> Held<T> {
    reuse numbers::{largest as most, first as begin};
}

mod numbers {
    pub fn first<T, U>(t: T, _: U) -> T {
        t
    }
    pub fn largest<T: PartialOrd + Copy, const N: usize>(of: [T; N]) -> T {
        let mut most = of[0];
        for one in of {
            if one > most {
                most = one;
            }
        }
        most
    }
    pub const fn double(n: i32) -> i32 {
        2 * n
    }
    pub unsafe fn read(p: *const i32) -> i32 {
        unsafe { *p }
    }
    pub fn count() -> impl Iterator<Item = u32> {
        1..4
    }
}
reuse numbers::{double as quadruple, read} { self }
reuse numbers::count as counted;
reuse numbers::double { self + 1 }

/* before what it calls is */
reuse later as sooner { self * 10 }
reuse numbers::double as later { self + 5 }

trait Provided {
    fn held(&self) -> &Square;
    reuse Shape::{area as inner_area, apply} { self.held() }
}
impl Provided for Named {
    fn held(&self) -> &Square {
        &self.1
    }
}

const KNOWN: i32 = double(20);

fn main() {
    let mut n = Named("n", Square(3));
    println!("{} {} {} {}", n.0, Shape::area(&n), Named::sides(), Square::sides());
    Shape::grow(&mut n, 2);
    println!("{} {}", Shape::area(&n), n.inner_area());
    println!("{} {}", n.pick(&[1u8, 2, 3], 1), Provided::apply(&n, |x| x + 1));
    println!("{}", Shape::unwrap(n));
    let c = Counted(Square(4));
    println!("{} {}", Area::area(&c), c.twice());
    join::<'_, u8, i32, 3, &str>(&1u8, &5, "x");
    join_byte::<'_, u32, 9, bool>(&1, &6, true);
    join_known(&2u8, &8, 'c');
    again::<'_, i64, 2, i8>(&1, &-1, -2);
    println!("{} {}", Held::<u8>::most([3, 9, 4]), Held::<u8>::begin("a", 1));
    println!("{} {} {}", KNOWN + quadruple(1), sooner(1), unsafe { read(&12) });
    let mut sum = 0;
    for n in counted() {
        sum += n;
    }
    println!("{}", sum);
}
