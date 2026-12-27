/* rust-fail-flags: --edition=2021 */
/* what an index is of is borrowed before the index is evaluated */
#![allow(unused)]

use core::ops::{Index, IndexMut};

struct Many([u8; 4]);
impl Many {
    fn count(&self) -> usize {
        4
    }
}
impl Index<usize> for Many {
    type Output = u8;
    fn index(&self, at: usize) -> &u8 {
        &self.0[at]
    }
}
impl IndexMut<usize> for Many {
    fn index_mut(&mut self, at: usize) -> &mut u8 {
        &mut self.0[at]
    }
}

fn main() {
    let mut many = Many([1; 4]);
    let last = many[many.count() - 1];
    many[many.count() - 1] = 3;
    let mut plain = [1u8; 4];
    plain[plain.len() - 1] = 3;
}
