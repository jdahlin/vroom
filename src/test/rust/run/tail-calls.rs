/* rust-run-target: x86_64 */
/* (elsewhere a tail call has no argument in memory yet) */
/* `become f(..)`: what is here is dropped before the call, and the call's frame
   takes the place of this one's */
#![feature(explicit_tail_calls)]
#![allow(incomplete_features)]

static mut ORDER: u32 = 0;

struct Noted(u32);
impl Drop for Noted {
    fn drop(&mut self) {
        unsafe { ORDER = ORDER * 10 + self.0 }
    }
}

fn last() {
    let _three = Noted(3);
}

fn first() {
    let _two = Noted(2);
    let _one = Noted(1);
    become last();
}

fn count(n: u64, to: u64) -> u64 {
    if n >= to {
        return n;
    }
    become count(n + 1, to)
}

fn swapped<T>(a: T, b: T) -> (T, T) {
    fn pair<T>(a: T, b: T) -> (T, T) {
        (a, b)
    }
    become pair(b, a)
}

fn indexed(i: usize) -> usize {
    fn same(i: usize) -> usize {
        i
    }
    fn twice(i: usize) -> usize {
        i * 2
    }
    let all: [fn(usize) -> usize; 2] = [same, twice];
    become all[i](i)
}

/* more than there are registers for, and structures: they go where the caller's
   own are, after all of them are read */
struct Large([u64; 5]);
fn many(n: u64, a: u64, b: u64, c: u64, d: u64, e: u64, f: u64, g: u64) -> u64 {
    if n == 0 {
        return a + b * 2 + c * 3 + d * 4 + e * 5 + f * 6 + g * 7;
    }
    become many(n - 1, b, c, d, e, f, g, a)
}
fn swaps(n: u64, mut x: Large, y: Large, of: u8) -> Large {
    if n == 0 {
        return Large([x.0[0], y.0[0], x.0[4], y.0[4], of as u64]);
    }
    x.0[4] += 1;
    become swaps(n - 1, y, x, of ^ 1)
}

/* small ones, which Apple's convention packs, through a pointer */
type Small = fn(u32, [u64; 7], u8, u16, bool, i8, u32, u8, f32, i64, [f64; 8], f32, f64) -> u64;
fn small(
    n: u32, r: [u64; 7], a: u8, b: u16, c: bool, d: i8, e: u32, f: u8, g: f32, h: i64,
    v: [f64; 8], i: f32, j: f64,
) -> u64 {
    if n == 0 {
        assert!(r[6] == 7 && v[7] == 8.0);
        println!("{a} {b} {c} {d} {e} {f} {g} {h} {i} {j}");
        return r[0] + a as u64;
    }
    let next = [small as Small, small][n as usize % 2];
    become next(
        n - 1, r, f, b.rotate_left(8), !c, -d, e + 1, a, i, -h, v, g, j + 0.5,
    )
}

/* values that are kept over a call, and an argument used twice */
#[inline(never)]
fn same(n: u64) -> u64 {
    n
}
fn twice(n: u64, x: Large, y: Large, sum: u64) -> u64 {
    let at = same(n % 5) as usize;
    let sum = sum + x.0[at] * same(3) + y.0[4 - at];
    if n == 0 {
        return sum;
    }
    let z = Large(x.0);
    become twice(n - 1, z, Large([y.0[at] + 1; 5]), sum)
}

/* through a table */
trait Steps {
    fn step(&self, n: u64, x: Large, y: Large, a: u64, b: u64, c: u64, d: u64, e: u8) -> u64;
}
struct Up<'a>(&'a u64);
impl Steps for Up<'_> {
    fn step(&self, n: u64, x: Large, y: Large, a: u64, b: u64, c: u64, d: u64, e: u8) -> u64 {
        if n == 0 {
            return x.0[1] * 1000 + y.0[1] * 100 + a * 10 + e as u64 + self.0;
        }
        become self.step(n - 1, y, x, b, c, d, a, e ^ 3)
    }
}

fn main() {
    println!("{}", small(100_001, [1, 2, 3, 4, 5, 6, 7], 200, 0x1234, true, -5, 70_000, 9, 1.5,
        -6_000_000_000, [1., 2., 3., 4., 5., 6., 7., 8.], 2.5, 0.25));
    println!("{}", twice(100_000, Large([1, 2, 3, 4, 5]), Large([6; 5]), 0));
    let table: &dyn Steps = &Up(&5000);
    println!("{}", table.step(100_001, Large([1; 5]), Large([2; 5]), 1, 2, 3, 4, 7));
    println!("{}", many(1_000_000, 1, 2, 3, 4, 5, 6, 7));
    let made = swaps(1_000_001, Large([1; 5]), Large([2; 5]), 7).0;
    println!("{} {} {} {} {}", made[0], made[1], made[2], made[3], made[4]);
    first();
    assert!(unsafe { ORDER } == 123);
    assert!(count(0, 3000000) == 3000000);
    let (a, b) = swapped([1u64, 2, 3, 4], [5, 6, 7, 8]);
    assert!(a[0] == 5 && b[3] == 4);
    assert!(indexed(0) == 0 && indexed(1) == 2);
}
