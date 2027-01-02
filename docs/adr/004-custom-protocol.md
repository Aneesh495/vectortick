# ADR-004: Custom VTP1 Wire Protocol

## Status

Accepted

## Context

The system needs a wire protocol for market data transmission. Options considered:

1. **Standard Protocol**: FIX, SBE, Protobuf
2. **Existing Market Data Protocol**: ITCH, OUCH
3. **Custom Protocol**: VTP1

## Decision

We will implement a **custom wire protocol (VTP1)** optimized for our synthetic market data.

### Protocol Design

#### Frame structure

VTP1 version 1 uses a 40-byte big-endian header, as implemented in
`FrameHeader`. CRC32C covers the entire header with the CRC field set
to zero, followed by the payload. There is no separate CRC trailer.

| Offset | Field | Bytes |
|---:|---|---:|
| 0 | Magic `VTP1` | 4 |
| 4 | Version | 1 |
| 5 | Message type | 1 |
| 6 | Flags | 2 |
| 8 | Payload length | 4 |
| 12 | Session ID | 4 |
| 16 | Sequence | 8 |
| 24 | Send timestamp (ns) | 8 |
| 32 | CRC32C | 4 |
| 36 | Reserved (zero) | 4 |

#### Message types and payload lengths

| Name | Code | Payload bytes |
|---|---:|---:|
| StreamMetadata | 0 | 32 |
| Quote | 1 | 40 |
| Trade | 2 | 40 |
| BookDelta | 3 | 48 |
| Status | 4 | 16 |
| Heartbeat | 5 | 8 |
| EndOfStream | 255 | 0 |

The version-1 decoder rejects a different payload length and does not
accept compressed frames: compression is defined as a future extension,
not implemented decompression. Metadata has a zero reserved byte and
time resolution values 0 (ns), 1 (us), 2 (ms). BookDelta fields occupy
44 bytes; the remaining four bytes are reserved and are always written
as zero by the encoder. Older encoders did not initialize these bytes,
so readers continue to ignore that historical padding. CRC-valid
payloads that fail the message contract do not advance decode state.

See [messages.hpp](../../include/vectortick/protocol/messages.hpp) for
field offsets and [frame.hpp](../../include/vectortick/protocol/frame.hpp)
for the wire implementation.

## Rationale

### Why Not FIX?

| Aspect | FIX | VTP1 |
|--------|-----|------|
| Encoding | Text | Binary |
| Size | Large | Compact |
| Parsing | Slow | Fast |
| Adoption | Industry standard | Custom |

FIX is designed for human readability and interoperability, but market data systems need efficiency.

### Why Not SBE (Simple Binary Encoding)?

| Aspect | SBE | VTP1 |
|--------|-----|------|
| Flexibility | Schema-based | Fixed |
| Overhead | Message headers | Minimal |
| Learning curve | Moderate | Simple |

SBE is excellent but adds complexity for our use case.

### Why Not ITCH?

ITCH is exchange-specific with complex message types. Our synthetic data has simpler requirements.

### Why Custom VTP1?

1. **Optimized for our use case**: No unnecessary fields
2. **Simple implementation**: Easy to understand and debug
3. **Efficient**: Binary encoding, minimal overhead
4. **Extensible**: Version field allows evolution

## Consequences

### Positive
- Efficient encoding (binary, minimal overhead)
- Fast parsing (fixed offsets, no variable-length fields)
- Simple implementation
- Easy to debug (fixed structure)
- Extensible (version field)

### Negative
- Not interoperable with standard protocols
- Must maintain encoder/decoder
- Schema evolution requires version handling

### Mitigations
- Provide adapters for standard formats (FIX, SBE)
- Document protocol thoroughly
- Use semantic versioning for changes

## Implementation

### Encoder
```cpp
FrameEncoder encoder;

// Encode quote
Quote quote{.instrument_id = 42, .side = Side::Bid, ...};
auto result = encoder.encode_quote(quote, sequence);
```

### Decoder
```cpp
FrameDecoder decoder;

auto result = decoder.decode(buffer, size);
if (!result.ok()) { /* handle error */ }

Frame frame = result.value();
switch (frame.message_type) {
    case MessageType::Quote:
        Quote quote = decode_quote(frame.payload);
        // Process quote...
        break;
}
```

## Files

- [protocol/frame.hpp](../../include/vectortick/protocol/frame.hpp)
- [protocol/messages.hpp](../../include/vectortick/protocol/messages.hpp)
- [protocol/decoder.hpp](../../include/vectortick/protocol/decoder.hpp)

## Future Considerations

1. **Compression**: Add optional compression flag
2. **Encryption**: Add optional encryption flag
3. **Batching**: Support multiple messages per frame
4. **Schema Registry**: Consider integration for schema evolution
