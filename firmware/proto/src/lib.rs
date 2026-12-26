//! The eye box's wire format, for the box and for whatever talks to it: `docs/contracts/eye-box.md`, parts 1, 2, 4 and 5, byte by byte.
//!
//! It carries every number that fits its field and decides nothing: whether a value is allowed is the box's question. Nothing here
//! allocates, and no input makes it panic.
//!
//! What came over the line goes through a [`Deframer`], byte by byte. Each run that it gives goes to [`decode_request`] at the box, to
//! [`decode_from_box`] at the tracker. **Every [`Fault`], from either, is one bad frame.**
#![no_std]
#![forbid(unsafe_code)]

mod cobs;
mod crc;
mod msg;
mod record;

pub use cobs::{Deframer, cobs_decode, cobs_encode};
pub use crc::crc16;
pub use msg::{
    Batch, FromBox, KINDS, Payload, Records, Report, Request, Status, Wire, decode_from_box, decode_request, encode_from_box,
    encode_request, kind,
};
pub use record::{DELAY_MORE, DELAY_NONE, RecordWord};

/// The contract's version, the first byte of every body.
pub const VERSION: u8 = 1;
/// 8 data bits, no parity, 1 stop bit.
pub const BOX_BAUD: u32 = 1_000_000;
/// The longest body, with its CRC.
pub const MAX_BODY: usize = 300;
/// The longest run before the `0x00` that ends it: a body of 300 without a zero.
pub const MAX_ENCODED: usize = 302;
/// The most records in one batch.
pub const MAX_RECORDS: usize = 64;

/// Why a frame is refused, in the order in which a reader looks.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Fault {
    /// More than 302 bytes before the `0x00`, or a body of more than 300.
    Long,
    /// A zero inside, or a group that runs past the end.
    Cobs,
    /// A body under 5 bytes.
    Short,
    Crc,
    Version,
    /// Kind 0x40, or a frame that went the wrong way.
    Kind,
    /// A payload that has not the length of its kind.
    Length,
    /// An answer with a status that is not in the list.
    Status,
}

impl Fault {
    /// The contract's word for it.
    pub const fn name(self) -> &'static str {
        match self {
            Fault::Long => "long",
            Fault::Cobs => "cobs",
            Fault::Short => "short",
            Fault::Crc => "crc",
            Fault::Version => "version",
            Fault::Kind => "kind",
            Fault::Length => "length",
            Fault::Status => "status",
        }
    }
}
