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

fn main() {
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
