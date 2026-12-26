/* rust-run-needs: core newer */
/* another crate's #[non_exhaustive] enum may have more variants */
use std::sync::atomic::Ordering;

fn which(a: Ordering) -> u32 {
    match a {
        Ordering::Relaxed => 1,
        Ordering::Release => 2,
        Ordering::Acquire => 3,
        Ordering::AcqRel => 4,
        Ordering::SeqCst => 5,
    }
}

#[non_exhaustive]
enum Own {
    A,
    B,
}

fn own(a: Own) -> u32 {
    match a {
        Own::A => 1,
        Own::B => 2,
    }
}

fn main() {
    which(Ordering::Relaxed);
    own(Own::A);
    own(Own::B);
}
