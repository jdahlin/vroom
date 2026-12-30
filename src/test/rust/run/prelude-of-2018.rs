/* rust-run-edition: 2018 */
/* TryFrom, TryInto and FromIterator are in no prelude before 2021: a crate's
   own methods of these names are the only ones */
trait IntoSmall {
    fn try_into(self) -> i32;
}
impl IntoSmall for i32 {
    fn try_into(self) -> i32 {
        self + 1
    }
}
trait FromSmall {
    fn try_from(x: u8) -> Self;
    fn from_iter(x: u8) -> Self;
}
impl FromSmall for u32 {
    fn try_from(x: u8) -> Self {
        x as u32 + 2
    }
    fn from_iter(x: u8) -> Self {
        x as u32 + 3
    }
}

fn main() {
    println!("{}", 1i32.try_into());
    println!("{} {}", u32::try_from(1), u32::from_iter(1));
}
