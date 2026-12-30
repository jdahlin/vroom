/* rust-run-needs: newer std */
/* an impl whose `where`s are of constants of its parameters: what is known of
   those is no part of finding their values */
#![allow(incomplete_features)]
#![feature(generic_const_exprs)]

trait Size {
    const N: usize;
}
impl Size for u8 {
    const N: usize = 3;
}
impl Size for u16 {
    const N: usize = 2;
}

struct Row<I: Size>([u8; I::N])
where
    [u8; I::N]: Sized;

impl<I: Size, J: Size> std::ops::Mul<Row<J>> for Row<I>
where
    [u8; I::N]: Sized,
    [u8; J::N]: Sized,
{
    type Output = Row<J>;
    fn mul(self, by: Row<J>) -> Row<J> {
        Row([self.0[0] * by.0[0]; J::N])
    }
}

fn main() {
    println!("{:?}", (Row::<u8>([5; 3]) * Row::<u16>([4; 2])).0);
}
