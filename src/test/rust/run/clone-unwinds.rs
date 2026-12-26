/* A clone() that panics drops the elements that were cloned before it. */
/* rust-run-needs: newer std */
use std::cell::Cell;
use std::panic::{AssertUnwindSafe, catch_unwind};
use std::rc::Rc;

struct Counted(Rc<Cell<i32>>);

impl Clone for Counted {
    fn clone(&self) -> Self {
        assert!(self.0.get() != 5);
        self.0.set(self.0.get() + 1);
        Counted(self.0.clone())
    }
}

impl Drop for Counted {
    fn drop(&mut self) {
        self.0.set(self.0.get() - 1);
    }
}

fn main() {
    let count = Rc::new(Cell::new(3));
    let one = || Counted(count.clone());
    let array = [one(), one(), one()];
    println!("{}", catch_unwind(AssertUnwindSafe(|| array.clone())).is_err());
    println!("{}", count.get());
    let tuple = (one(), 1, one());
    count.set(4);
    println!("{}", catch_unwind(AssertUnwindSafe(|| tuple.clone())).is_err());
    println!("{}", count.get());
}
