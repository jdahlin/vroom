/* a round of a repetition that takes no token could be repeated for ever */
macro_rules! empty {
    ($($(),+)*) => { 1 };
}

fn main() {
    let _ = empty!(x);
}
