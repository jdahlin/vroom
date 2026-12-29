/* rust-run-needs: newer std */
// what a pattern leaves of an array is dropped in rustc's order, also by a
// panic, and however long the array is
use std::sync::atomic::{AtomicU64, Ordering::Relaxed};

static COUNT: AtomicU64 = AtomicU64::new(0);
static SUM: AtomicU64 = AtomicU64::new(0);

struct Counted(u64);
impl Drop for Counted {
    fn drop(&mut self) {
        COUNT.fetch_add(1, Relaxed);
        SUM.fetch_add(self.0, Relaxed);
    }
}

fn first(all: [Counted; 3000]) -> Counted {
    let [x, ..] = all;
    x
}
fn two(all: [Counted; 3000]) -> (Counted, Counted) {
    let [_, x, .., y] = all;
    (x, y)
}
fn numbered<const N: usize>() -> [Counted; N] {
    std::array::from_fn(|i| Counted(i as u64 + 1))
}

struct Told(u32);
impl Drop for Told {
    fn drop(&mut self) {
        print!("{} ", self.0);
        if self.0 == 5 {
            panic!("at five");
        }
    }
}
fn third(all: [Told; 100]) -> Told {
    let [_, _, x, ..] = all;
    x
}

fn main() {
    let x = first(numbered());
    println!("{} {}", x.0, COUNT.load(Relaxed));
    drop(x);
    let (x, y) = two(numbered());
    println!("{} {} {}", x.0, y.0, COUNT.load(Relaxed));
    drop((x, y));
    println!("{} {}", COUNT.load(Relaxed), SUM.load(Relaxed));
    let failed = std::panic::catch_unwind(|| {
        let x = third(std::array::from_fn(|i| Told(i as u32 + 1)));
        println!("got {}", x.0);
    });
    println!("{}", failed.is_err());
}
