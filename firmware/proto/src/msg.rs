use crate::{Fault, MAX_BODY, MAX_ENCODED, MAX_RECORDS, VERSION, cobs_decode, cobs_encode, crc16};

/// The bit that makes an answer's kind of a request's.
const ANSWER: u8 = 0x80;
/// A batch that comes unasked.
const BATCH: u8 = 0xC0;
/// The kind whose answer would look like a batch: never used.
const NEVER: u8 = BATCH & !ANSWER;
/// A body without its payload: `version`, `kind`, `seq` and the CRC.
const AROUND: usize = 5;

// Bytes ----------------------------------------------------------------------------------------------------------------------------------

/// A body that is being written. What does not fit is remembered, and makes no frame. No type here holds that much today.
struct Body {
    bytes: [u8; MAX_BODY],
    length: usize,
    fits: bool,
}

impl Body {
    fn new(kind: u8, seq: u8) -> Self {
        let mut body = Body { bytes: [0; MAX_BODY], length: 0, fits: true };
        body.put(&[VERSION, kind, seq]);
        body
    }

    fn put(&mut self, more: &[u8]) {
        match self.bytes.get_mut(self.length..).and_then(|room| room.get_mut(..more.len())) {
            Some(place) => {
                place.copy_from_slice(more);
                self.length += more.len();
            }
            None => self.fits = false,
        }
    }

    fn finish(mut self) -> Option<Wire> {
        let crc = crc16(self.bytes.get(..self.length)?);
        crc.put(&mut self);
        if !self.fits {
            return None;
        }
        let mut wire = Wire { bytes: [0; MAX_ENCODED + 1], length: 0 };
        let (_end, room) = wire.bytes.split_last_mut()?;
        wire.length = cobs_encode(self.bytes.get(..self.length)?, room)? + 1;
        Some(wire)
    }
}

/// A frame as it goes over the line, with the `0x00` that ends it.
#[derive(Clone, Debug)]
pub struct Wire {
    bytes: [u8; MAX_ENCODED + 1],
    length: usize,
}

impl Wire {
    pub fn as_bytes(&self) -> &[u8] {
        self.bytes.get(..self.length).unwrap_or(&[])
    }
}

/// A number as the contract's tables name it: little-endian, without padding.
trait Number: Sized {
    fn put(self, body: &mut Body);
    /// The first one of `rest`, which then begins after it.
    fn take(rest: &mut &[u8]) -> Option<Self>;
}

macro_rules! numbers {
    ($($number:ty)*) => {$(
        impl Number for $number {
            fn put(self, body: &mut Body) {
                body.put(&self.to_le_bytes());
            }

            fn take(rest: &mut &[u8]) -> Option<Self> {
                let (first, after) = rest.split_first_chunk()?;
                *rest = after;
                Some(Self::from_le_bytes(*first))
            }
        }
    )*};
}
numbers!(u8 u16 u32 u64 i32);

/// A body's `kind`, `seq` and payload, after every check that needs no knowledge of the kind.
fn open<'a>(run: &[u8], room: &'a mut [u8; MAX_ENCODED]) -> Result<(u8, u8, &'a [u8]), Fault> {
    if run.len() > MAX_ENCODED {
        return Err(Fault::Long);
    }
    let length = cobs_decode(run, room)?;
    if length > MAX_BODY {
        return Err(Fault::Long);
    }
    let body = room.get(..length).ok_or(Fault::Long)?;
    let (said, crc) = body.split_last_chunk().ok_or(Fault::Short)?;
    let [version, kind, seq, payload @ ..] = said else {
        return Err(Fault::Short);
    };
    if crc16(said) != u16::from_le_bytes(*crc) {
        return Err(Fault::Crc);
    }
    if *version != VERSION {
        return Err(Fault::Version);
    }
    Ok((*kind, *seq, payload))
}

// Requests -------------------------------------------------------------------------------------------------------------------------------

/// The payload of a request whose kind is not in the table.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Payload {
    bytes: [u8; MAX_BODY - AROUND],
    length: usize,
}

impl Payload {
    /// None for more than a body holds.
    pub fn new(payload: &[u8]) -> Option<Self> {
        let mut bytes = [0; MAX_BODY - AROUND];
        bytes.get_mut(..payload.len())?.copy_from_slice(payload);
        Some(Payload { bytes, length: payload.len() })
    }

    pub fn as_bytes(&self) -> &[u8] {
        self.bytes.get(..self.length).unwrap_or(&[])
    }
}

/// The contract's table of requests: kind, name, payload.
macro_rules! requests {
    ($($number:literal $constant:ident $variant:ident $name:literal { $($field:ident: $type:ty),* })*) => {
        /// Every request's kind by its name.
        pub mod kind {
            $(pub const $constant: u8 = $number;)*
        }

        /// Every request's name in the contract, and its kind.
        pub const KINDS: &[(&str, u8)] = &[$(($name, $number)),*];

        /// What the tracker asks of the box. The fields are the contract's, and a number stands in them whether it is allowed or not.
        #[derive(Clone, Debug, PartialEq, Eq)]
        pub enum Request {
            $($variant { $($field: $type),* },)*
            /// A kind that is not in the table. The box answers [`Status::UnknownKind`].
            Unknown { kind: u8, payload: Payload },
        }

        impl Request {
            /// The kind on the wire, which [`FromBox::Status`] repeats.
            pub fn kind(&self) -> u8 {
                match self {
                    $(Request::$variant { .. } => $number,)*
                    Request::Unknown { kind, .. } => *kind,
                }
            }

            fn put(&self, body: &mut Body) {
                match self {
                    $(Request::$variant { $($field),* } => { $((*$field).put(body);)* })*
                    Request::Unknown { payload, .. } => body.put(payload.as_bytes()),
                }
            }

            /// None if the payload has not the length of its kind.
            fn take(kind: u8, payload: &[u8]) -> Option<Self> {
                let mut rest = payload;
                let request = match kind {
                    $($number => Request::$variant { $($field: Number::take(&mut rest)?),* },)*
                    _ => return Some(Request::Unknown { kind, payload: Payload::new(payload)? }),
                };
                rest.is_empty().then_some(request)
            }
        }
    };
}

requests! {
    0x01 REPORT Report "report" {}
    0x02 TRAIN Train "train" { rate_hz: u16, body_every: u8 }
    0x03 EYE Eye "eye" { eye: u8, what: u8, at: u32 }
    0x04 RECORDS Records "records" { run: u8, first: u32, n: u8 }
    0x10 HEAD_FIXED HeadFixed "head_fixed" { confirm: u64 }
    0x11 DARK Dark "dark" { silence: u8 }
    0x12 LAMP Lamp "lamp" { mv: u16 }
    0x13 SESSION_OPEN SessionOpen "session_open" { session: u64, head: u8, confirm: u64, lamp_mv: u16, lamps: u8, flash_delay_us: u16, flash_us: u16 }
    0x14 SESSION_RESUME SessionResume "session_resume" { session: u64, head: u8, confirm: u64, lamp_mv: u16, lamps: u8, flash_delay_us: u16, flash_us: u16 }
    0x15 SESSION_CONFIRM SessionConfirm "session_confirm" { session: u64, head: u8, confirm: u64 }
    0x16 SESSION_CLOSE SessionClose "session_close" { session: u64 }
    0x17 LAMP_ALIVE LampAlive "lamp_alive" { confirm: u64 }
    0x18 NO_ANIMAL NoAnimal "no_animal" { confirm: u64 }
    0x19 BEHAVIOR_LAMPS BehaviorLamps "behavior_lamps" { lamps: u8, flash_delay_us: u16, flash_us: u16 }
    0x1A BEHAVIOR_RETURN BehaviorReturn "behavior_return" { session: u64, number: u64 }
    0x20 RELAY Relay "relay" { on: u8 }
    0x21 MOVE Move "move" { slide: u8, steps: i32 }
}

/// None for what is no request: an unknown one with a kind that is in the table, that is never used, or that is an answer's.
pub fn encode_request(seq: u8, request: &Request) -> Option<Wire> {
    let kind = request.kind();
    if matches!(request, Request::Unknown { .. }) && (kind & ANSWER != 0 || kind == NEVER || KINDS.iter().any(|(_, known)| *known == kind)) {
        return None;
    }
    let mut body = Body::new(kind, seq);
    request.put(&mut body);
    body.finish()
}

/// At the box: a run from the [`Deframer`], its `seq` and what it asks.
pub fn decode_request(run: &[u8]) -> Result<(u8, Request), Fault> {
    let mut room = [0; MAX_ENCODED];
    let (kind, seq, payload) = open(run, &mut room)?;
    if kind & ANSWER != 0 || kind == NEVER {
        return Err(Fault::Kind);
    }
    Ok((seq, Request::take(kind, payload).ok_or(Fault::Length)?))
}

// Answers and batches --------------------------------------------------------------------------------------------------------------------

macro_rules! statuses {
    ($($number:literal $variant:ident $name:literal)*) => {
        /// The one byte that answers every request but `report`, and `records` where it can be given.
        #[derive(Clone, Copy, Debug, PartialEq, Eq)]
        pub enum Status {
            $($variant = $number,)*
        }

        impl Status {
            pub const ALL: &[Status] = &[$(Status::$variant),*];

            /// The contract's name for it.
            pub const fn name(self) -> &'static str {
                match self {
                    $(Status::$variant => $name,)*
                }
            }

            /// None for a number that is not in the list.
            pub const fn from_number(number: u8) -> Option<Self> {
                match number {
                    $($number => Some(Status::$variant),)*
                    _ => None,
                }
            }
        }
    };
}

statuses! {
    0 Ok "ok"
    1 SessionOpen "session_open"
    2 OutOfRange "out_of_range"
    3 NotNow "not_now"
    4 BadImage "bad_image"
    5 UnknownKind "unknown_kind"
    6 NotConfirmed "not_confirmed"
    7 AnotherSession "another_session"
    8 NotKept "not_kept"
}

macro_rules! report {
    ($($field:ident: $type:ty),* $(,)?) => {
        /// The 74 bytes that answer `report`: the contract's part 4, by its fields' names and in their order.
        /// Its numbers are as they came: a `head` that the contract does not name is never to be taken for the one expected.
        #[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
        pub struct Report {
            $(pub $field: $type,)*
        }

        impl Report {
            fn put(&self, body: &mut Body) {
                $(self.$field.put(body);)*
            }

            fn take(payload: &[u8]) -> Option<Self> {
                let mut rest = payload;
                let report = Report { $($field: Number::take(&mut rest)?),* };
                rest.is_empty().then_some(report)
            }
        }
    };
}

report! {
    fw_major: u8,
    fw_minor: u8,
    fw_patch: u8,
    boot_count: u32,
    reset_cause: u8,
    uptime_ms: u32,
    train_hz: u16,
    body_every: u8,
    run: u8,
    pulse: u32,
    left_what: u8,
    left_sent: u32,
    left_exposures: u32,
    left_wrong: u32,
    right_what: u8,
    right_sent: u32,
    right_exposures: u32,
    right_wrong: u32,
    setup: u8,
    plate: u8,
    head: u8,
    dark_why: u8,
    lamps_why: u8,
    released: u8,
    setup_left_s: u16,
    session: u64,
    lamp_mv: u16,
    lamps: u8,
    relay: u8,
    barcode_age_ms: u16,
    faults: u32,
    bad_frames: u16,
}

/// A batch's records, 1 to 64 of them: [`crate::RecordWord`] packs and unpacks each.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Records {
    words: [u32; MAX_RECORDS],
    n: u8,
}

impl Records {
    /// None for none, or for more than 64.
    pub fn new(records: &[u32]) -> Option<Self> {
        let mut words = [0; MAX_RECORDS];
        words.get_mut(..records.len())?.copy_from_slice(records);
        let n = u8::try_from(records.len()).ok()?;
        (n > 0).then_some(Records { words, n })
    }

    pub fn as_words(&self) -> &[u32] {
        self.words.get(..usize::from(self.n)).unwrap_or(&[])
    }
}

/// The records of some pulses in a row. On the wire `n` stands after `first`; here it is how many `records` there are.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Batch {
    pub boot_count: u32,
    pub run: u8,
    /// The first record's pulse.
    pub first: u32,
    /// The left eye's totals in this run, up to and with this batch's last record.
    pub left_exposures: u32,
    pub left_wrong: u32,
    pub right_exposures: u32,
    pub right_wrong: u32,
    pub records: Records,
}

impl Batch {
    fn put(&self, body: &mut Body) {
        self.boot_count.put(body);
        self.run.put(body);
        self.first.put(body);
        self.records.n.put(body);
        self.left_exposures.put(body);
        self.left_wrong.put(body);
        self.right_exposures.put(body);
        self.right_wrong.put(body);
        for word in self.records.as_words() {
            word.put(body);
        }
    }

    fn take(payload: &[u8]) -> Option<Self> {
        let rest = &mut { payload };
        let (boot_count, run, first) = (Number::take(rest)?, Number::take(rest)?, Number::take(rest)?);
        let n = u8::take(rest)?;
        let (left_exposures, left_wrong) = (Number::take(rest)?, Number::take(rest)?);
        let (right_exposures, right_wrong) = (Number::take(rest)?, Number::take(rest)?);
        let mut words = [0; MAX_RECORDS];
        let records = words.get_mut(..usize::from(n))?;
        for word in records.iter_mut() {
            *word = Number::take(rest)?;
        }
        let records = Records::new(records)?;
        rest.is_empty().then_some(Batch { boot_count, run, first, left_exposures, left_wrong, right_exposures, right_wrong, records })
    }
}

/// What the box says.
#[derive(Clone, Debug, PartialEq, Eq)]
pub enum FromBox {
    /// The answer to a request of this `kind`, which is the request's own, without bit 7.
    Status { kind: u8, status: Status },
    /// The answer to `report`.
    Report(Report),
    /// The answer to `records`, if it can be given.
    Records(Batch),
    /// One that comes unasked. Its `seq` is a count of its own.
    Batch(Batch),
}

/// None for an answer that no box gives: a status to `report`, `ok` to `records`, or an answer to what is no request.
pub fn encode_from_box(seq: u8, said: &FromBox) -> Option<Wire> {
    let kind = match said {
        FromBox::Status { kind: kind::REPORT, .. } | FromBox::Status { kind: kind::RECORDS, status: Status::Ok } => return None,
        FromBox::Status { kind, .. } if *kind & ANSWER != 0 || *kind == NEVER => return None,
        FromBox::Status { kind, .. } => *kind | ANSWER,
        FromBox::Report(_) => kind::REPORT | ANSWER,
        FromBox::Records(_) => kind::RECORDS | ANSWER,
        FromBox::Batch(_) => BATCH,
    };
    let mut body = Body::new(kind, seq);
    match said {
        FromBox::Status { status, .. } => (*status as u8).put(&mut body),
        FromBox::Report(report) => report.put(&mut body),
        FromBox::Records(batch) | FromBox::Batch(batch) => batch.put(&mut body),
    }
    body.finish()
}

/// At the tracker: a run from the [`Deframer`], its `seq` and what the box says.
pub fn decode_from_box(run: &[u8]) -> Result<(u8, FromBox), Fault> {
    let mut room = [0; MAX_ENCODED];
    let (kind, seq, payload) = open(run, &mut room)?;
    if kind & ANSWER == 0 {
        return Err(Fault::Kind);
    }
    let said = match (kind & !ANSWER, payload) {
        (NEVER, _) => FromBox::Batch(Batch::take(payload).ok_or(Fault::Length)?),
        (kind::REPORT, _) => FromBox::Report(Report::take(payload).ok_or(Fault::Length)?),
        (kind, [number]) => {
            let status = Status::from_number(*number).ok_or(Fault::Status)?;
            if (kind, status) == (kind::RECORDS, Status::Ok) {
                return Err(Fault::Length); // records without any
            }
            FromBox::Status { kind, status }
        }
        (kind::RECORDS, _) => FromBox::Records(Batch::take(payload).ok_or(Fault::Length)?),
        _ => return Err(Fault::Length),
    };
    Ok((seq, said))
}
