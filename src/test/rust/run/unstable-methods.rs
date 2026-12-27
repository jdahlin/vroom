/* rust-run-needs: newer std */
/* rust-run-edition: 2021 */
/* A method that the library has not promised is passed over for the program's own */
trait Between: Iterator + Sized {
    fn intersperse(self, by: Self::Item) -> Vec<Self::Item>
    where
        Self::Item: Copy,
    {
        let mut all = Vec::new();
        for one in self {
            if !all.is_empty() {
                all.push(by);
            }
            all.push(one);
        }
        all
    }
}
impl<I: Iterator> Between for I {}

fn main() {
    println!("{:?}", [1, 2, 3].into_iter().intersperse(0));
}
