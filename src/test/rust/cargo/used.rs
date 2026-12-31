// a crate that app.rs uses, compiled as cargo asks for it
mod inner;
pub use inner::answer;

#[cfg(feature = "large")]
pub const SIZE: &str = "large";
#[cfg(not(feature = "large"))]
pub const SIZE: &str = "small";
