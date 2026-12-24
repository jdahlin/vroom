// println! and write!: the options, and how each type is written

use std::fmt;

#[derive(Debug, Clone, Copy, PartialEq)]
struct Point {
    x: i32,
    y: f64,
}
#[derive(Debug)]
struct Wrapped(u8, &'static str);
#[derive(Debug)]
struct Unit;
#[derive(Debug)]
enum Shape {
    Empty,
    Circle(f32),
    Box { width: u32, height: u32 },
}

struct Hexadecimal(u32);
impl fmt::Display for Hexadecimal {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        write!(f, "<{:#06x}>", self.0)?;
        f.write_str("!")
    }
}
struct Name(&'static str);
impl fmt::Display for Name {
    fn fmt(&self, f: &mut fmt::Formatter) -> fmt::Result {
        f.pad(self.0)
    }
}

fn main() {
    println!("{} {} {}", 0, -5i8, u64::MAX);
    println!("{}", i64::MIN);
    println!("[{:5}] [{:<5}] [{:^5}] [{:>5}] [{:05}] [{:+}]", 42, 42, 42, 42, -42, 42);
    println!("[{:*^9}] [{:->6}] [{:x<4}]", "mid", 'c', true);
    println!("{:x} {:X} {:o} {:b} {:#x} {:#b} {:#010b}", 255, 255, 8, 5, 255, 5, 5);
    println!("{:x} {:x}", -1i8, -1i32);
    println!("{} {} {} {} {}", 1.0, 0.1, 1.5e10, 1e21, 1e-7);
    println!("{:?} {:?} {:?} {:?} {:?}", 1.0, 0.1, 1e16, 1e-7, 123456789.125f64);
    println!("{} {:?} {}", 0.1f32, 16777216f32, 1.0f32 / 3.0);
    println!("{:.2} {:.0} {:8.3} {:<8.1}| {:+.1}", 3.14159, 2.5, 1.0 / 3.0, 9.99, 1.25);
    println!("{} {} {} {:?}", f64::NAN, f64::INFINITY, -f64::INFINITY, -0.0);
    println!("{0} {1} {0} {name}", 1, 2, name = "n");
    let width = 7;
    let value = 1.5;
    println!("[{value:>8}] [{value:.3}] [{width}]");
    println!("{{}} {{{}}}", 1);
    println!("{} {:?} {:?}", 'x', 'x', '\'');
    println!("{:?} {:?}", "tab\t\"quote\" \\ \n", "å\u{1}");
    println!("[{:.3}] [{:6.2}]", "abcdef", "xyz");
    println!("{:?} {:?} {:?}", Point { x: 1, y: 2.0 }, Wrapped(3, "w"), Unit);
    println!("{:?} {:?}", Shape::Empty, Shape::Circle(1.5));
    println!("{:?}", Shape::Box { width: 2, height: 3 });
    println!("{:?} {:?} {:?}", (1, "a"), (1,), ());
    println!("{:?} {:?}", [1, 2, 3], [[1u8; 2]; 2]);
    println!("{:?} {:?}", &[1.5, 2.0][..], Some("s"));
    println!("{:?} {:?}", None::<i32>, Ok::<i32, ()>(4));
    println!("{} [{:>4}] [{:<4}]", Hexadecimal(255), Name("ab"), Name("ab"));
    println!("{:02}:{:02}", 5, 7);
    print!("a");
    print!("b\n");
    println!();
    println!("åäö {}", "→");
}
