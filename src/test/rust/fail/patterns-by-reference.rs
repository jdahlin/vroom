// `ref mut` borrows the place that is matched as mutable.
use std::ops::Deref;

struct Shared(Option<i32>);

impl Deref for Shared {
    type Target = Option<i32>;
    fn deref(&self) -> &Option<i32> {
        &self.0
    }
}

fn main() {
    let s = Shared(Some(1));
    if let Some(ref mut x) = *s {
        *x = 2;
    }
    let o = Some(1);
    if let Some(ref mut y) = o {
        *y = 2;
    }
    let r = &o;
    match *r {
        Some(ref mut z) => *z = 2,
        None => {}
    }
    let Some(ref mut w) = o else { return };
    *w = 3;
}
