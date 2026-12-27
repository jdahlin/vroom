/* rust-run-needs: newer std */
/* What attributes say of where things are: a program's own allocator, a static
   of each thread, a section, a weak definition, and modules without the
   standard prelude. */
#![feature(thread_local, linkage)]
use std::alloc::{GlobalAlloc, Layout, System};
use std::cell::Cell;
use std::sync::atomic::{AtomicUsize, Ordering::Relaxed};

struct Counting { made: AtomicUsize, gone: AtomicUsize, grown: AtomicUsize }
unsafe impl GlobalAlloc for Counting {
    unsafe fn alloc(&self, l: Layout) -> *mut u8 { self.made.fetch_add(l.size(), Relaxed); unsafe { System.alloc(l) } }
    unsafe fn dealloc(&self, p: *mut u8, l: Layout) { self.gone.fetch_add(l.size(), Relaxed); unsafe { System.dealloc(p, l) } }
    unsafe fn realloc(&self, p: *mut u8, l: Layout, n: usize) -> *mut u8 { self.grown.fetch_add(n, Relaxed); unsafe { System.realloc(p, l, n) } }
}
#[global_allocator]
static A: Counting = Counting { made: AtomicUsize::new(0), gone: AtomicUsize::new(0), grown: AtomicUsize::new(0) };

#[thread_local]
static MINE: Cell<u32> = Cell::new(7);
#[thread_local]
static mut ZERO: [u64; 4] = [0; 4];

#[used]
#[unsafe(link_section = ".mine")]
static PLACED: [u8; 4] = *b"here";
#[unsafe(link_section = ".code")]
#[inline(never)]
fn placed(n: u32) -> u32 { n + PLACED[1] as u32 }
#[linkage = "weak"]
#[unsafe(no_mangle)]
extern "C" fn attributes_newer_weak() -> i32 { 3 }
#[unsafe(no_mangle)]
static ATTRIBUTES_NEWER_NAMED: i32 = 11;
unsafe extern "C" { #[link_name = "ATTRIBUTES_NEWER_NAMED"] static AGAIN: i32; }

mod bare {
    #![no_implicit_prelude]
    pub fn drop(n: i32) -> i32 { n + 1 }
    pub mod inner { pub fn f() -> i32 { let v = ::std::vec::Vec::<i32>::new(); super::drop(v.len() as i32) } }
}

fn main() {
    let before = (A.made.load(Relaxed), A.gone.load(Relaxed), A.grown.load(Relaxed));
    let mut v: Vec<u64> = Vec::with_capacity(4);
    v.extend([1, 2, 3, 4]);
    v.reserve_exact(4);
    let b = Box::new([0u8; 100]);
    drop(b);
    println!("{} {} {}", A.made.load(Relaxed) - before.0, A.gone.load(Relaxed) - before.1, A.grown.load(Relaxed) - before.2);
    MINE.set(8);
    unsafe { ZERO[2] = 5 };
    let other = std::thread::spawn(|| { MINE.set(MINE.get() + 100); (MINE.get(), unsafe { ZERO[2] }) }).join().unwrap();
    println!("{} {} {:?}", MINE.get(), unsafe { ZERO[2] }, other);
    println!("{} {} {}", placed(1), attributes_newer_weak(), unsafe { AGAIN });
    println!("{}", bare::inner::f());
}
