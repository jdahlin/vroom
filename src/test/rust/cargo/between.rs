// a crate that shared.rs's object is used in, and that has one itself
pub fn count_there() -> u32 {
    shared::count() + shared::adder(10)(0)
}

pub fn name_of<T: shared::Named>(it: &T) -> &'static str {
    it.name()
}

pub fn times_there() -> u32 {
    shared::times(|n| n + 100)
}
