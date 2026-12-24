use super::*;

pub struct Square { pub side: i64 }
impl Area for Square { fn area(&self) -> i64 { side::squared(self.side) } }

mod side;
