pub struct Roll(pub u8);
pub fn version() -> &'static str {
    env!("CARGO_PKG_VERSION")
}
#[macro_export]
macro_rules! newest {
    () => {
        $crate::version()
    };
}
