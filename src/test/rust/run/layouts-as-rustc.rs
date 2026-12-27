/* where rustc puts what #[repr(Rust)] leaves open: a program may only rely on
   it by asserting it, and programs do */
use core::mem::{align_of, offset_of, size_of};

struct Grouped {
    byte: u8,
    word: u32,
    four: [u8; 4],
}
#[repr(packed)]
struct Packed {
    byte: u8,
    word: u32,
}
/* the bool goes to the end: that is further from the start than it has room
   behind it */
struct Ended {
    pair: (u8, bool),
    wide: [u16; 4],
}
enum Both {
    Nothing,
    One(u32),
    Two(u32),
}
/* no tag, though one takes no more room: it leaves more values */
enum Filled {
    Flag(bool, u32),
    Other(u16),
}
enum Never {}
enum Absent {
    First,
    Second(&'static u8),
    Third(Never),
}
#[repr(u8)]
enum Apart {
    Low = 1,
    High = 250,
}
macro_rules! word {
    (type) => { 1 };
    (r#type) => { 2 };
    (name) => { 3 };
    (r#name) => { 4 };
}

fn main() {
    assert!(size_of::<Grouped>() == 12 && offset_of!(Grouped, byte) == 8);
    assert!(offset_of!(Grouped, word) == 0 && offset_of!(Grouped, four) == 4);
    assert!(offset_of!(Packed, byte) == 0 && offset_of!(Packed, word) == 1);
    assert!(size_of::<Packed>() == 5 && align_of::<Packed>() == 1);
    assert!(offset_of!(Ended, wide) == 0 && offset_of!(Ended, pair) == 8);
    assert!(offset_of!((u32, u8), 0) == 0 && offset_of!((u8, bool), 1) == 1);
    assert!(size_of::<Both>() == 8 && size_of::<Option<Option<Both>>>() == 8);
    assert!(size_of::<Filled>() == 8 && size_of::<Absent>() == size_of::<&u8>());
    assert!(size_of::<Option<Apart>>() == 1);

    /* the tag of Both is as wide as its fields, all of it */
    let mut some = [Some(Both::One(1)), None, Some(Both::Nothing), Some(Both::Two(9))];
    let mut sum = 0;
    for one in &mut some {
        sum = sum * 10 + match one {
            None => 1,
            Some(Both::Nothing) => 2,
            Some(Both::One(n)) => *n + 2,
            Some(Both::Two(n)) => *n,
        };
        *one = Some(Both::Nothing);
    }
    assert!(sum == 3129);
    assert!(match some[1] { Some(Both::Nothing) => true, _ => false });
    let kinds = [Filled::Flag(true, 7), Filled::Other(5), Filled::Flag(false, 2)];
    let mut all = 0;
    for kind in &kinds {
        all = all * 10 + match kind {
            Filled::Flag(true, n) => *n,
            Filled::Flag(false, n) => *n + 1,
            Filled::Other(n) => *n as u32,
        };
    }
    assert!(all == 753);
    assert!([word!(type), word!(r#type), word!(name), word!(r#name)] == [1, 2, 3, 4]);
}
