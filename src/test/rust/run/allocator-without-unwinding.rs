/* rust-run-needs: newer std */
/* rust-run-flags: -Cpanic=abort */
// a program's own allocator is asked also where no panic unwinds
use std::alloc::{GlobalAlloc, Layout, System};
use std::sync::atomic::{AtomicUsize, Ordering};

struct Counting;
static ASKED: AtomicUsize = AtomicUsize::new(0);

unsafe impl GlobalAlloc for Counting {
    unsafe fn alloc(&self, layout: Layout) -> *mut u8 {
        ASKED.fetch_add(1, Ordering::Relaxed);
        unsafe { System.alloc(layout) }
    }
    unsafe fn dealloc(&self, at: *mut u8, layout: Layout) {
        unsafe { System.dealloc(at, layout) }
    }
}

#[global_allocator]
static ALLOCATOR: Counting = Counting;

fn main() {
    let before = ASKED.load(Ordering::Relaxed);
    let made: Vec<Box<u32>> = (0..10).map(Box::new).collect();
    println!("{} {}", made.len(), ASKED.load(Ordering::Relaxed) - before);
}
