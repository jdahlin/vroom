/* An operator whose left operand is what another impl says, by an operand whose
   type is not known yet: (big >> 1) + 2 waits for the 1. */
use std::ops::*;
#[derive(Clone, Debug)] pub struct Big(i64);
macro_rules! both { ($t:ty) => { impl Div<$t> for Big { type Output = Big; fn div(self, o: $t) -> Big { Big(self.0 / o as i64) } }
 impl Div<&$t> for Big { type Output = Big; fn div(self, o: &$t) -> Big { Big(self.0 / *o as i64) } } } }
both!(u32); both!(u64); both!(i32);
impl Div<Big> for Big { type Output = Big; fn div(self, o: Big) -> Big { Big(self.0 / o.0) } }
impl Div<&Big> for Big { type Output = Big; fn div(self, o: &Big) -> Big { Big(self.0 / o.0) } }
impl<'a> Sub<&'a Big> for Big { type Output = Big; fn sub(self, o: &Big) -> Big { Big(self.0 - o.0) } }
impl Sub for Big { type Output = Big; fn sub(self, o: Big) -> Big { Big(self.0 - o.0) } }
impl Add for Big { type Output = Big; fn add(self, o: Big) -> Big { Big(self.0 + o.0) } }
impl Shr<u32> for Big { type Output = Big; fn shr(self, o: u32) -> Big { Big(self.0 >> o) } }
impl Shr<i32> for Big { type Output = Big; fn shr(self, o: i32) -> Big { Big(self.0 >> o) } }
fn main() { let a = Big(27); let mut c: Big = (a.clone() - &Big(3)) / 3u32; c = ((Big(9) - &c) >> 1) + (Big(16) >> 1); println!("{:?}", c); }
