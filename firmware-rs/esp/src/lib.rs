//! BDLMiner V3 ESP32 firmware library.
//!
//! This crate provides hardware-specific utilities for the ESP32 boards,
//! including PSRAM detection and board features.

mod system;
pub use system::has_psram;
