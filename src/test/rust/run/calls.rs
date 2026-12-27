// how values are passed: small and large structures, floats, references to
// slices, function pointers, recursion, C's own functions

#[derive(Debug, Clone, Copy, PartialEq)]
struct Small(u8, u16);
#[derive(Debug, Clone, Copy, PartialEq)]
struct Mixed {
    a: f64,
    b: i32,
}
#[derive(Debug, Clone, Copy, PartialEq)]
struct Large {
    items: [u64; 5],
    tail: u8,
}
#[derive(Debug, Clone, Copy, PartialEq)]
struct Empty;

fn small(s: Small, more: u16) -> Small {
    Small(s.0 + 1, s.1 + more)
}
fn mixed(m: Mixed, scale: f64) -> Mixed {
    Mixed { a: m.a * scale, b: m.b - 1 }
}
fn large(mut l: Large, e: Empty, i: usize) -> Large {
    l.items[i] += 1;
    l.tail = if e == Empty { 9 } else { 8 };
    l
}
fn many(a: i32, b: i32, c: i32, d: i32, e: i32, f: i32, g: i32, h: i64, i: u8, m: Mixed, s: &str) -> i64 {
    let sum = a + b * 2 + c * 3 + d * 4 + e * 5 + f * 6 + g * 7;
    sum as i64 + h + i as i64 + m.b as i64 + s.len() as i64
}
fn apply(f: fn(i32) -> i32, x: i32) -> i32 {
    f(f(x))
}
fn triple(x: i32) -> i32 {
    x * 3
}
fn ackermann(m: u32, n: u32) -> u32 {
    match (m, n) {
        (0, n) => n + 1,
        (m, 0) => ackermann(m - 1, 1),
        (m, n) => ackermann(m - 1, ackermann(m, n - 1)),
    }
}
fn is_even(n: u32) -> bool {
    if n == 0 { true } else { is_odd(n - 1) }
}
fn is_odd(n: u32) -> bool {
    n != 0 && is_even(n - 1)
}

unsafe extern "C" {
    fn abs(x: i32) -> i32;
    fn strlen(s: *const u8) -> usize;
}

#[unsafe(no_mangle)]
pub extern "C" fn twice(x: i32) -> i32 {
    x * 2
}

static TABLE: [fn(i32) -> i32; 2] = [triple, negated];
fn negated(x: i32) -> i32 {
    -x
}

fn main() {
    println!("{:?}", small(Small(1, 2), 300));
    println!("{:?}", mixed(Mixed { a: 1.5, b: 3 }, 2.0));
    let l = Large { items: [1, 2, 3, 4, 5], tail: 0 };
    println!("{:?} {:?}", large(l, Empty, 3), l);
    println!("{}", many(1, 2, 3, 4, 5, 6, 7, 1000, 200, Mixed { a: 0.0, b: 5 }, "four"));
    println!("{} {}", apply(triple, 2), apply(TABLE[1], 2));
    println!("{} {}", ackermann(2, 3), is_even(10));
    println!("{}", unsafe { abs(-3) + strlen(b"hello\0".as_ptr()) as i32 });
    println!("{}", twice(21));
    let mut x = 5;
    let p = &mut x as *mut i32;
    unsafe {
        *p += 1;
        println!("{} {}", *p, p.is_null());
    }
    let mut a = 1;
    let mut b = 2;
    std::mem::swap(&mut a, &mut b);
    let old = std::mem::replace(&mut a, 7);
    println!("{} {} {}", a, b, old);
    println!("{} {}", std::mem::size_of::<Large>(), std::mem::size_of::<Mixed>());
}
