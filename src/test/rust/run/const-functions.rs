use std::mem::size_of;
const fn factorial(n: u64) -> u64 { if n == 0 { 1 } else { n * factorial(n - 1) } }
const fn fibonacci(n: usize) -> usize {
    let mut a = 0; let mut b = 1; let mut i = 0;
    while i < n { let next = a + b; a = b; b = next; i += 1; }
    a
}
const fn table() -> [u32; 256] {
    let mut made = [0u32; 256];
    let mut i = 0;
    while i < 256 {
        let mut c = i as u32;
        let mut k = 0;
        while k < 8 { if c & 1 != 0 { c = 0xedb88320 ^ (c >> 1); } else { c >>= 1; } k += 1; }
        made[i] = c;
        i += 1;
    }
    made
}
static CRC: [u32; 256] = table();
const SMALL: usize = fibonacci(10);
#[derive(Debug, Clone, Copy, PartialEq)]
struct Point { x: i32, y: i32 }
impl Point {
    const ORIGIN: Point = Point::new(0, 0);
    const fn new(x: i32, y: i32) -> Point { Point { x, y } }
    const fn moved(self, by: i32) -> Point { Point { x: self.x + by, y: self.y - by } }
}
static START: Point = Point::new(3, 4).moved(10);
static PLACES: [Point; 3] = [Point::ORIGIN, Point::new(1, 2), Point::new(5, 6).moved(1)];
static NAME: &str = pick(true);
static WHERE: &Point = &Point::new(7, 8);
const fn pick(first: bool) -> &'static str { if first { "first" } else { "second" } }
enum Shape { Circle(u32), Square { side: u32 }, Empty }
const fn area(s: &Shape) -> u32 { match s { Shape::Circle(r) => 3 * *r * *r, Shape::Square { side } => *side * *side, Shape::Empty => 0 } }
static AREAS: [u32; 3] = [area(&Shape::Circle(2)), area(&Shape::Square { side: 5 }), area(&Shape::Empty)];
enum Code { A = fibonacci(7) as isize, B, C = -(factorial(3) as isize) }
const fn wide(n: u32) -> u128 { let mut x = 1u128; let mut i = 0; while i < n { x = x * 10 + 7; i += 1; } x / 3 }
static WIDE: u128 = wide(30);
static MAYBE: Option<Point> = Some(Point::new(1, 1));
static NONE: Option<&'static Point> = None;
struct Buffer<const N: usize> { bytes: [u8; N] }
impl<const N: usize> Buffer<N> {
    const LAST: usize = less(N);
    const fn new() -> Self { Buffer { bytes: [1; N] } }
}
const fn less(n: usize) -> usize { n - 1 }
const LIMIT: u8 = less(43) as u8;
fn kind(x: u8) -> &'static str { match x { LIMIT => "limit", 0..=9 => "digit", _ => "other" } }
static TEXTS: [&str; 2] = [pick(false), "literal"];
static FUNCTION: fn(u64) -> u64 = factorial;
const HALF: f64 = half(5.0);
const fn half(x: f64) -> f64 { x / 2.0 }
static HALVES: [f64; 2] = [half(3.0), HALF];
fn main() {
    let a = [0u8; fibonacci(6)];
    println!("{} {} {}", a.len(), size_of::<[u16; SMALL]>(), size_of::<Buffer<{ fibonacci(8) }>>());
    println!("{:x} {:x} {:x}", CRC[1], CRC[128], CRC[255]);
    println!("{:?} {:?} {} {:?}", START, PLACES, NAME, WHERE);
    println!("{:?} {} {} {}", AREAS, Code::A as i32, Code::B as i32, Code::C as i32);
    println!("{} {:?} {:?}", WIDE, MAYBE, NONE);
    println!("{} {}", Buffer::<9>::LAST, Buffer::<4>::new().bytes.len());
    println!("{} {} {}", kind(42), kind(4), kind(200));
    println!("{:?} {} {:?}", TEXTS, FUNCTION(5), HALVES);
    const INNER: [u64; 4] = { let mut t = [0; 4]; let mut i = 0; while i < 4 { t[i] = factorial(i as u64 + 10); i += 1; } t };
    println!("{:?}", INNER);
}
