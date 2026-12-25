/* a constant as a pattern: a struct, an enum, a tuple, an array, what a
   reference leads to; one of a type or a trait too, which was taken for a
   number and never matched */
#[derive(Clone, Copy, PartialEq, Eq, Debug)]
struct I(u16);
#[derive(PartialEq, Eq)]
struct Pair { a: u8, b: i32 }
#[derive(PartialEq, Eq)]
enum Shape { Dot, Line(u8), Box { w: u8, h: char } }

const ONE: I = I(1);
const PAIR: Pair = Pair { a: 1, b: -2 };
const TUPLE: (u8, char, bool) = (1, 'x', true);
const SOME: Option<u8> = Some(3);
const NOTHING: Option<u8> = None;
const TEXT: &str = "text";
const EMPTY: &str = "";
const BYTES: &[u8] = &[1, 2];
const ARRAY: [i8; 3] = [1, -1, 0];
const LINE: Shape = Shape::Line(7);
const BOX: Shape = Shape::Box { w: 1, h: 'h' };
const HALF: (f32, f64) = (0.5, -0.0);
const REFERENCE: &I = &I(5);
const UNIT: () = ();
const MARK: *const u8 = 1 as *const u8;
const NULL: *const u8 = std::ptr::null();
const fn made(n: u16) -> I { I(n * 2) }
const MADE: I = made(4);

impl I {
    const A: Self = Self(1);
    const B: Self = I(6);
    const NAME: &'static str = "name";
    const N: u16 = 9;
}
trait Marked { const MARK: (u8, I); const PLAIN: u8; }
impl Marked for u8 { const MARK: (u8, I) = (8, I(8)); const PLAIN: u8 = 1; }
impl Marked for u16 { const MARK: (u8, I) = (16, I::B); const PLAIN: u8 = 2; }
struct Many<const K: u8>;
impl<const K: u8> Many<K> { const BOTH: (u8, bool) = (K, K > 3); }

fn of_type(i: I) -> u8 { match i { I::A => 1, I::B | ONE => 2, MADE => 3, _ => 0 } }
fn in_tuple(i: I, c: char) -> u8 { match (i, c) { (I::A, 'x') => 1, (I::B, _) => 2, _ => 0 } }
fn through(i: &I) -> u8 { match *i { I::A => 1, _ => 0 } }
fn referred(i: &I) -> bool { matches!(i, REFERENCE) }
fn pair(p: &Pair) -> bool { match p { &PAIR => true, _ => false } }
fn whole(x: Option<u8>) -> u8 { match x { NOTHING => 0, SOME => 1, Some(n) => n } }
fn text(s: &str) -> u8 { match s { TEXT => 1, EMPTY => 2, I::NAME => 3, _ => 0 } }
fn bytes(b: &[u8]) -> bool { if let BYTES = b { true } else { false } }
fn shape(s: Shape) -> u8 { match s { LINE => 1, BOX => 2, Shape::Dot => 3, Shape::Line(_) | Shape::Box { .. } => 4 } }
fn marked(x: (u8, I)) -> u8 { match x { <u8 as Marked>::MARK => 1, <u16 as Marked>::MARK => 2, (u16::PLAIN, _) => 3, _ => 0 } }
fn many(x: (u8, bool)) -> u8 { match x { Many::<2>::BOTH => 2, Many::<4>::BOTH => 4, _ => 0 } }

fn main() {
    println!("{} {} {} {}", of_type(I(1)), of_type(I(6)), of_type(I(8)), of_type(I(2)));
    println!("{} {} {} {}", in_tuple(I(1), 'x'), in_tuple(I(1), 'y'), in_tuple(I(6), 'x'), in_tuple(I(0), 'x'));
    println!("{} {} {} {}", through(&I(1)), through(&I(2)), referred(&I(5)), referred(&I(1)));
    println!("{} {}", pair(&Pair { a: 1, b: -2 }), pair(&Pair { a: 1, b: 2 }));
    println!("{} {} {}", whole(None), whole(Some(3)), whole(Some(9)));
    println!("{} {} {} {} {}", text("text"), text(""), text("name"), text("texts"), text("tex"));
    println!("{} {} {}", bytes(&[1, 2]), bytes(&[1, 2, 3]), bytes(&[2, 1]));
    println!("{} {} {}", shape(Shape::Line(7)), shape(Shape::Box { w: 1, h: 'h' }), shape(Shape::Dot));
    println!("{} {}", shape(Shape::Line(8)), shape(Shape::Box { w: 1, h: 'i' }));
    println!("{} {} {} {}", marked((8, I(8))), marked((16, I(6))), marked((2, I(0))), marked((8, I(6))));
    println!("{} {} {}", many((2, false)), many((4, true)), many((4, false)));
    for x in [f64::MAX, f64::INFINITY, 1.0] {
        println!("{}", match x { f64::MAX => "greatest", f64::INFINITY => "infinite", _ => "other" });
    }
    let a = 7u8;
    for p in [&a as *const u8, NULL, MARK] {
        println!("{}", match p { MARK => "mark", NULL => "null", _ => "address" });
    }
    println!("{}", match (1, 'x', true) { TUPLE => 1, _ => 0 });
    println!("{} {}", matches!([1, -1, 0], ARRAY), matches!([1, 1, 0], ARRAY));
    println!("{} {}", matches!((0.5, 0.0), HALF), matches!((0.25, 0.0), HALF));
    println!("{} {}", match () { UNIT => 1 }, match 9 { I::N => 1, _ => 0 });
}
