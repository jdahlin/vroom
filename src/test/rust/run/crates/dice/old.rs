pub struct Roll(pub u32);
pub fn version() -> &'static str {
    env!("CARGO_PKG_VERSION")
}
