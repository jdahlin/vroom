// constants take the types the checker found; repr(C), enums without a tag,
// guards on or-patterns, a struct's base, and a fmt that fails
use std::fmt;
use std::mem::size_of;

const HALF: i64 = (u64::MAX / 2) as i64;

fn constants() {
    println!("{} {}", u64::MAX > 5, (u64::MAX / 2) as i64);
    println!("{} {}", !(5 > 3) as i32, 300u16 as u8);
    println!("{} {}", -1i8 as u32, 5 < u8::MAX as i64);
    println!("{} {} {}", HALF, 1u64 << 40, (1u64 << 40) > 1 << 3);
    println!("{} {}", -5 / 2 < 0, i64::MIN < 0);
    let a = [7; (u64::MAX > 5) as usize + 1];
    println!("{:?}", a);
}

#[repr(C)]
#[derive(Debug, Clone, Copy, PartialEq)]
enum Shape {
    Wide(u8, u64),
    Small(u8),
    Named { x: u16, y: u8 },
    Unit,
}
#[repr(C)]
enum Signed {
    Low = -5,
    Next,
}
#[repr(C)]
struct Holder {
    a: u8,
    e: Signed,
    b: u8,
}

fn representation() {
    println!("{} {}", size_of::<Shape>(), size_of::<Signed>());
    println!("{} {}", size_of::<Holder>(), Signed::Next as i32);
    let h = Holder { a: 1, e: Signed::Low, b: 3 };
    println!("{} {} {}", h.a, h.e as i32, h.b);
    println!("{:?} {:?}", Shape::Wide(1, 2), Shape::Small(3));
    println!("{:?} {:?}", Shape::Named { x: 4, y: 5 }, Shape::Unit);
    println!("{}", Shape::Wide(1, 2) == Shape::Wide(1, 3));
}

#[derive(Debug, Clone, PartialEq)]
enum Text<'a> {
    Nothing,
    Is(&'a str),
}
#[derive(Debug, Clone, Copy, PartialEq)]
enum Number<'a> {
    Is(&'a i32),
    Nothing,
}
struct Node<'a> {
    value: i32,
    next: Option<&'a Node<'a>>,
}
static NONE: Option<&i32> = None;
static SOME: Option<&i32> = Some(&7);
static TEXTS: [Option<&str>; 2] = [None, Some("x")];

unsafe extern "C" {
    fn strchr(s: *const u8, c: i32) -> Option<&'static u8>;
}
fn increment(x: i32) -> i32 {
    x + 1
}
extern "C" fn pick(a: Option<&i32>, f: Option<fn(i32) -> i32>) -> Option<&i32> {
    if f.is_some() { a } else { None }
}

fn pointers() {
    let x = 5;
    let mut o: Option<&i32> = None;
    println!("{:?} {}", o, o.is_none());
    o = Some(&x);
    println!("{:?} {}", o, o == Some(&5));
    let nested: Option<Option<&i32>> = Some(None);
    println!("{:?} {}", nested, size_of::<Option<Option<&i32>>>());
    println!("{} {}", size_of::<Option<&i32>>(), size_of::<Option<&str>>());
    println!("{} {}", size_of::<Option<fn()>>(), size_of::<Number>());
    println!("{:?} {:?}", Text::Nothing, Text::Is("a").clone());
    println!("{:?} {:?}", Number::Nothing, Number::Is(&3));
    println!("{}", Text::Is("") == Text::Nothing);
    println!("{:?} {:?} {:?}", NONE, SOME, TEXTS);
    println!("{:?} {:?}", pick(o, None), pick(o, Some(increment)));
    let text = "abc\0".as_ptr();
    unsafe { println!("{:?} {:?}", strchr(text, 98), strchr(text, 100)) }
    let first = Node { value: 1, next: None };
    let second = Node { value: 2, next: Some(&first) };
    let mut at = Some(&second);
    while let Some(node) = at {
        println!("{}", node.value);
        at = node.next;
    }
}

fn count(n: &mut i32) -> bool {
    *n += 1;
    false
}

fn guards() {
    println!("{}", match (1, 2) { (x, _) | (_, x) if x == 2 => x, _ => 99 });
    let mut n = 0;
    let r = match (1, (2, 3)) {
        (a, (b, _)) | (b, (a, _)) if count(&mut n) || a > b => a * 10 + b,
        _ => 0,
    };
    println!("{} {}", r, n);
    let r = match ((1, 2), (3, 4)) {
        ((a, _) | (_, a), (b, _) | (_, b)) if { n += 1; a + b == 6 } => a * 10 + b,
        _ => 1,
    };
    println!("{} {}", r, n);
    let r = match Some((3, 4)) {
        None => 0,
        Some((x, 3)) | Some((_, x)) | Some((x, _)) if x < 4 => x,
        _ => 99,
    };
    println!("{}", r);
    /* the reference's example: both alternatives match */
    let mut n = 0;
    match 1 {
        1 | _ if { n += 1; false } => {}
        _ => {}
    }
    println!("{}", n);
    let mut n = 0;
    let r = match (3, Some(1)) {
        (1 | 2 | 3, Some(0..=1) | None) if { n += 1; n > 1 } => 1,
        _ => 2,
    };
    println!("{} {}", r, n);
}

struct Three {
    a: i32,
    b: i32,
    c: i32,
}
fn five() -> i32 {
    print!("five ");
    5
}
fn base() -> Three {
    print!("base ");
    Three { a: 1, b: 2, c: 3 }
}

struct Fails;
impl fmt::Display for Fails {
    fn fmt(&self, _f: &mut fmt::Formatter) -> fmt::Result {
        Err(fmt::Error)
    }
}
impl fmt::Debug for Fails {
    fn fmt(&self, f: &mut fmt::Formatter) -> fmt::Result {
        f.write_str("part")?;
        Err(fmt::Error)
    }
}
#[derive(Debug)]
struct Holds {
    a: i32,
    b: Fails,
    c: i32,
}
struct Tries;
impl fmt::Display for Tries {
    fn fmt(&self, f: &mut fmt::Formatter) -> fmt::Result {
        if write!(f, "a{}b", Fails).is_ok() {
            write!(f, " went on")?;
        }
        let holds = Holds { a: 1, b: Fails, c: 2 };
        if write!(f, "{:?}", holds).is_ok() {
            write!(f, " went on")?;
        }
        write!(f, " stopped")
    }
}

fn main() {
    constants();
    representation();
    pointers();
    guards();
    let s = Three { a: five(), ..base() };
    println!("{} {} {}", s.a, s.b, s.c);
    println!("{}", Tries);
}
