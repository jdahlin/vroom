/* rust-run-needs: core */
/* A #[track_caller] function of an `extern "Rust"` block is told where from,
   and so is one that another crate names by its symbol
   (reference.attributes.codegen.track_caller). */
use core::panic::Location;

unsafe extern "Rust" {
    #[track_caller]
    safe fn tracked_for_the_test() -> u32;
    safe fn untracked_for_the_test() -> u32;
}

mod provides {
    use core::panic::Location;

    #[track_caller]
    #[unsafe(no_mangle)]
    fn tracked_for_the_test() -> u32 {
        Location::caller().line()
    }

    #[unsafe(no_mangle)]
    fn untracked_for_the_test() -> u32 {
        Location::caller().line()
    }
}

fn nested() -> u32 {
    tracked_for_the_test()
}

fn main() {
    let here = Location::caller().line();
    assert!(tracked_for_the_test() == here + 1);
    assert!(untracked_for_the_test() == 24);
    assert!(nested() == 29);
    /* (a pointer to it is told where it is declared) */
    let pointer: fn() -> u32 = tracked_for_the_test;
    assert!(pointer() == 9);
}
