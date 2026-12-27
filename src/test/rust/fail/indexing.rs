// a[i] by an impl of Index, and what has none.
use std::ops::{Index, IndexMut};

struct None_;
struct Read(i32);
struct Both(i32);

impl Index<u8> for Read {
    type Output = i32;
    fn index(&self, _: u8) -> &i32 {
        &self.0
    }
}

impl Index<u8> for Both {
    type Output = i32;
    fn index(&self, _: u8) -> &i32 {
        &self.0
    }
}

impl IndexMut<u8> for Both {
    fn index_mut(&mut self, _: u8) -> &mut i32 {
        &mut self.0
    }
}

fn main() {
    let a = [1, 2];
    a["x"];
    None_[0];
    let mut r = Read(1);
    r[0] = 5;
    let b = Both(1);
    b[0] = 5;
    let c = Both(1);
    c["x"];
    a[1u8];
    a[&0usize];
    a[..1u8];
}
