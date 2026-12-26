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

fn main() {
    first();
    assert!(unsafe { ORDER } == 123);
    assert!(count(0, 3000000) == 3000000);
    let (a, b) = swapped([1u64, 2, 3, 4], [5, 6, 7, 8]);
    assert!(a[0] == 5 && b[3] == 4);
    assert!(indexed(0) == 0 && indexed(1) == 2);
}
