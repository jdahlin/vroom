pub struct Roll(pub u8);
pub fn version() -> &'static str {
    env!("CARGO_PKG_VERSION")
}
pub fn place() -> &'static str {
    module_path!()
}
pub fn kind() -> &'static str {
    std::any::type_name::<Roll>()
}
#[macro_export]
macro_rules! newest {
    () => {
        $crate::version()
    };
}
