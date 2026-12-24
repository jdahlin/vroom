// format_args! and what is made of it: arguments used twice, by name and as
// widths, {:#?}, the user's own impls and Write, and the assertion macros
use std::fmt::{self, Write, Debug, Display};
#[derive(Debug, Clone)]
struct Point { x: i32, y: f64 }
#[derive(Debug)] struct Pair(u8, &'static str);
#[derive(Debug)] struct Unit;
#[derive(Debug)] enum Shape { Empty, Circle(f32), Rect { size: Point, tag: Option<Pair> } }
#[derive(Debug)] struct Generic<'a, T: ?Sized, const N: usize> { of: &'a T, all: [u8; N] }
struct V(i32);
impl fmt::LowerHex for V { fn fmt(&self, f: &mut fmt::Formatter) -> fmt::Result { fmt::LowerHex::fmt(&self.0, f) } }
impl Display for V {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        if f.alternate() { write!(f, "alt ")?; }
        if let Some(w) = f.width() { write!(f, "w{w} ")?; }
        if let Some(p) = f.precision() { write!(f, "p{} ", p)?; }
        write!(f, "[{}]{}{}{}", f.fill(), f.sign_plus(), f.sign_minus(), f.sign_aware_zero_pad())
    }
}
impl Debug for V { fn fmt(&self, f: &mut fmt::Formatter) -> fmt::Result { f.debug_struct("V").field("n", &self.0).finish() } }
struct Count(usize);
impl fmt::Write for Count { fn write_str(&mut self, s: &str) -> fmt::Result { if self.0 + s.len() > 20 { return Err(fmt::Error); } self.0 += s.len(); Ok(()) } }
fn show(x: &dyn Display) { println!("<{x}> <{x:>10}> <{:<10}>", x); }
fn args(a: fmt::Arguments) -> fmt::Result { let mut c = Count(0); c.write_fmt(a)?; println!("{} {}", c.0, a); Ok(()) }
fn next(n: &mut i32) -> i32 { *n += 1; *n }
fn main() {
    println!("{:?} {:#?}", Point { x: 1, y: 2.5 }, Point { x: 1, y: 2.5 });
    println!("{:#?}", (Pair(1, "a\n"), Unit, Shape::Empty, [1, 2], ()));
    println!("{:#?}", Shape::Rect { size: Point { x: 0, y: 0.0 }, tag: Some(Pair(9, "z")) });
    println!("{:?}", Shape::Rect { size: Point { x: 0, y: 0.0 }, tag: None });
    println!("{:?} {:5?} {:#x?} {:02X?}", Shape::Circle(1.5), Some(3), [10, 255], [10, 255]);
    println!("{:?}", Generic { of: "str", all: [1; 3] });
    println!("{:?}", Generic::<[i32], 0> { of: &[1, 2][..], all: [] });
    println!("{0:x} {0:#x} {0:08x} {0} {0:#} {0:+} {0:-} {0:*^7.3} {0:05} {0:?} {0:#?}", V(255));
    let (w, p) = (10, 3);
    println!("[{:w$}] [{:1$}] [{:.*}] [{:w$.p$}] [{:>1$.2$}] [{0:0$}]", 5, 6, 2, 1.23456, 9.87654, w = w, p = p);
    println!("[{:é^9}] [{:>>4}] [{:<<4}] [{: ^5}] [{:0^5}]", "mid", 1, 2, 3, 4);
    println!("{:b} {:#o} {:#X} {:#010b} {:+x} {:b}", -3i8, 64, 48879, 5, 7, u128::MAX);
    println!("{} {} {}", i128::MIN, u128::MAX, i64::MIN);
    println!("{} {:?} {} {}", f64::MAX, 0.0001, f32::MAX, 1e100);
    println!("{:.3} {:.0} {:.0} {:.1} {:.20}", 1.0005, 1.5, 2.5, 0.25, 0.1);
    println!("{:05} {:<5} {:^5} {:+} {:?} {:08.2} {:+.1?}", 1.5, 1.5, 1.5, 1.5, 1.0, -3.14159, 2.0);
    println!("{:5} {:<5}| {:?} {:05}", f64::NAN, f64::INFINITY, -0.0, f64::NEG_INFINITY);
    println!("{:?} {:?} {:?} {:?}", "q\"\\\t\r\n\u{7f}é", '\'', 'x', "its");
    println!("{:>5} {:<5}| {:^5}| {:?} {:>6?}|", true, false, 'c', true, "a");
    println!("{}", format_args!("{}{}", 1, format_args!("{:>3}", 2)));
    show(&1); show(&"two"); show(&3.5); show(&'x');
    println!("{:?} {:?}", args(format_args!("{}-{}", 1, "abc")), args(format_args!("{:30}", 1)));
    let mut n = 0;
    println!("{0} {1} {0} {2} {1}", next(&mut n), next(&mut n), next(&mut n));
    println!("{b} {a} {b:?} {}", 1, a = 2, b = "b");
    let mut c = Count(0);
    println!("{:?} {:?} {:?}", write!(c, "0123456789"), writeln!(c), write!(c, "0123456789"));
    println!("{}", c.0);
    println!("{:p} {:#p} {:12p}|", 16 as *const u8, 16 as *const u8, 16 as *const u8);
    println!("{:?} {:?} {:?}", 1..2, 1..=3, (1, "x", 'c', 2.0, true));
    println!("{:?} {:?} {:?}", Some(&Some(1)), Ok::<i32, ()>(2), Err::<(), _>("e"));
    println!("{:?} {:?}", std::cmp::Ordering::Less, fmt::Error);
    println!("{}", concat!("a", 1, 2.5, true, 'c'));
    print!("{{}} {{{}}}\n", 1);
    println!("{:?} {:?}", matches!(Some(3), Some(n) if n > 2), matches!(1, 2 | 3));
    println!("{v:>width$.prec$}", v = 3.14159, width = 8, prec = 2);
    println!("{:?}", &&&"deep");
    assert!(n == 3); assert!(n == 3, "n is {}", n); assert_eq!(n, 3); assert_eq!(n, 3, "x{}", 1); assert_ne!(n, 4);
    debug_assert!(true); debug_assert_eq!(1, 1); debug_assert_ne!(1, 2);
}
