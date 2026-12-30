/* A `move` closure takes a #[non_exhaustive] enum as a whole where it asks which
   variant it is, though it has only one; and `[A; 0]` makes no value of A. */

struct Loud(&'static str);

static mut DROPPED: usize = 0;

impl Drop for Loud {
    fn drop(&mut self) {
        unsafe { DROPPED += self.0.len() }
    }
}

fn dropped() -> usize {
    unsafe { DROPPED }
}

enum One {
    Only(i32, Loud),
}

#[non_exhaustive]
enum Open {
    Only(i32, Loud),
}

trait Named {
    fn number(&self) -> u8;
}

impl Named for u8 {
    fn number(&self) -> u8 {
        *self
    }
}

const LOUD: Loud = Loud("constant");

fn main() {
    let mut part = One::Only(1, Loud("a"));
    let first = move || match part {
        One::Only(x, _) => x,
    };
    part = One::Only(2, Loud("bb"));
    assert!(dropped() == 1);

    let mut whole = Open::Only(3, Loud("ccc"));
    let second = move || match whole {
        Open::Only(x, _) => x,
    };
    whole = Open::Only(4, Loud("dddd"));
    assert!(dropped() == 1);
    assert!(first() == 1 && second() == 3);
    drop((first, second));
    assert!(dropped() == 4);

    let none: [Loud; 0] = [LOUD; 0];
    let also: [Loud; 0] = [LOUD as Loud; 0];
    assert!(none.len() + also.len() == 0 && dropped() == 4);
    let made: [Loud; 0] = [Loud("eeeee"); 0];
    assert!(made.len() == 0 && dropped() == 9);
    drop((part, whole));
    assert!(dropped() == 15);
}
