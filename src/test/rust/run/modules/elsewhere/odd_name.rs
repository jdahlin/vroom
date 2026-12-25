mod inline {
    // relative to elsewhere/inline
    #[path = "deep.rs"]
    pub mod deep;
}
pub fn name() -> &'static str { inline::deep::NAME }
