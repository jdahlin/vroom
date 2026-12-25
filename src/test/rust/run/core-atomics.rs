/* rust-run-needs: core */
// core's atomics of every width, and Arc over them
use std::sync::Arc;
use std::sync::atomic::{
    AtomicBool, AtomicI8, AtomicI64, AtomicPtr, AtomicU16, AtomicU32, AtomicUsize, Ordering, fence,
};
static COUNT: AtomicUsize = AtomicUsize::new(3);
fn main() {
    println!(
        "{} {}",
        COUNT.fetch_add(2, Ordering::Relaxed),
        COUNT.load(Ordering::SeqCst)
    );
    println!(
        "{} {}",
        COUNT.fetch_sub(4, Ordering::Release),
        COUNT.load(Ordering::Acquire)
    );
    let b = AtomicBool::new(false);
    println!(
        "{} {}",
        b.swap(true, Ordering::AcqRel),
        b.load(Ordering::Relaxed)
    );
    println!(
        "{:?} {:?}",
        b.compare_exchange(true, false, Ordering::SeqCst, Ordering::Relaxed),
        b.compare_exchange(true, false, Ordering::SeqCst, Ordering::Relaxed)
    );
    println!(
        "{} {} {}",
        b.fetch_or(true, Ordering::SeqCst),
        b.fetch_nand(true, Ordering::SeqCst),
        b.fetch_xor(true, Ordering::SeqCst)
    );
    let i = AtomicI8::new(-100);
    println!(
        "{} {} {} {}",
        i.fetch_sub(100, Ordering::SeqCst),
        i.fetch_min(-3, Ordering::SeqCst),
        i.fetch_max(-120, Ordering::SeqCst),
        i.load(Ordering::SeqCst)
    );
    i.store(-1, Ordering::Release);
    println!(
        "{:?} {}",
        i.compare_exchange(-1, -7, Ordering::SeqCst, Ordering::SeqCst),
        i.fetch_and(0x3c, Ordering::SeqCst)
    );
    println!("{:?}", i);
    let u = AtomicU16::new(65535);
    println!(
        "{} {} {}",
        u.fetch_add(5, Ordering::SeqCst),
        u.fetch_max(60000, Ordering::SeqCst),
        u.fetch_min(7, Ordering::SeqCst)
    );
    println!("{:?}", u);
    let w = AtomicU32::new(0xffff_fff0);
    println!(
        "{} {}",
        w.fetch_nand(0xff, Ordering::SeqCst),
        w.fetch_add(1, Ordering::SeqCst)
    );
    println!(
        "{:?}",
        w.fetch_update(Ordering::SeqCst, Ordering::SeqCst, |x| if x < 5 {
            None
        } else {
            Some(x / 2)
        })
    );
    println!("{}", w.into_inner());
    let l = AtomicI64::new(i64::MIN);
    println!(
        "{} {}",
        l.fetch_sub(1, Ordering::SeqCst),
        l.fetch_max(4, Ordering::SeqCst)
    );
    println!("{:?}", l);
    let (mut x, mut y) = (1, 2);
    let p = AtomicPtr::new(&mut x);
    fence(Ordering::SeqCst);
    unsafe {
        *p.load(Ordering::SeqCst) += 5;
        *p.swap(&mut y, Ordering::SeqCst) += 1;
        *p.load(Ordering::Relaxed) += 1;
    }
    println!("{} {}", x, y);
    let mut a = Arc::new(vec![1, 2]);
    let c = Arc::clone(&a);
    println!("{} {:?}", Arc::strong_count(&a), Arc::ptr_eq(&a, &c));
    Arc::make_mut(&mut a).push(3);
    println!("{:?} {:?} {:?}", a, c, Arc::try_unwrap(c.clone()));
    let k = Arc::downgrade(&a);
    drop(a);
    println!("{:?}", k.upgrade());
    let s: Arc<str> = Arc::from("text");
    let d: Arc<dyn Fn(i32) -> i32> = Arc::new(|q| q * 3);
    println!("{} {}", s, d(5));
}
