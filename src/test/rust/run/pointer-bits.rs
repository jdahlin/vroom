/* rust-run-needs: newer std */
/* rust-run-edition: 2024 */
/* a pointer's bits are changed as a usize's are */
use std::sync::atomic::{AtomicPtr, Ordering::SeqCst};

fn main() {
    let mut n = 0u64;
    let p = &raw mut n;
    let a = AtomicPtr::new(p);
    let bits = || a.load(SeqCst).addr() - p.addr();
    println!("{} {}", a.fetch_or(5, SeqCst) == p, bits());
    println!("{} {}", a.fetch_and(!1, SeqCst).addr() - p.addr(), bits());
    println!("{} {}", a.fetch_xor(6, SeqCst).addr() - p.addr(), bits());
}
