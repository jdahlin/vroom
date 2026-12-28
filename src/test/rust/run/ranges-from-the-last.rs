/* rust-run-needs: newer std */
/* rust-run-flags: -Coverflow-checks=on */
/* An iterator without an end gives its type's last number, and only then panics,
where overflow is checked. */
#![feature(new_range_remainder)]

fn panics<T>(run: impl FnOnce() -> T + std::panic::UnwindSafe) -> bool {
    std::panic::catch_unwind(run).is_err()
}

fn main() {
    let mut it = core::range::RangeFrom::from(254u8..).into_iter();
    assert_eq!(it.next(), Some(254));
    assert_eq!(it.next(), Some(255));
    let mut same = it.clone();
    assert!(panics(move || same.next()));
    assert!(panics(move || it.remainder()));
}
