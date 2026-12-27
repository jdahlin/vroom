mod hidden {
    pub struct Inner;
}
pub struct Keeper {
    kept: u32,
}
fn own() {}
pub(crate) fn within() {}
#[cfg(open)]
pub fn opened() {}
pub fn uses(k: &Keeper) -> u32 {
    k.kept
}
