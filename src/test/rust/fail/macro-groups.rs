/* a fragment that a macro hands on is one token of its kind */
macro_rules! literal {
    ($l:literal) => { $l };
}
macro_rules! one_plus {
    (1 + 2) => { 3 };
}
macro_rules! give {
    ($e:expr) => { literal!($e) + one_plus!($e) };
}

fn main() {
    let _ = give!(1);
    let _ = give!(1 + 2);
}
