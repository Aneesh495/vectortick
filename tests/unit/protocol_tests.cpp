#include "test_framework.hpp"
#include "vectortick/protocol/decoder.hpp"
#include "vectortick/protocol/frame.hpp"
#include "vectortick/protocol/messages.hpp"
#include "vectortick/model/event.hpp"

using namespace vectortick;
using namespace vectortick::vtp1;

VT_TEST(protocol_tests, quote_bid_and_ask_preservation) {
    // Test that bid quote preserves bid price and qty
    CanonicalEvent bid_ev{};
    bid_ev.exchange_ts_ns = 1700000000123456789ULL;
    bid_ev.receive_ts_ns = 1700000000123456999ULL;
    bid_ev.sequence = 101;
    bid_ev.instrument_id = 42;
    bid_ev.event_type = EventType::Quote;
    bid_ev.side = Side::Bid;
    bid_ev.price_ticks = 550000;
    bid_ev.quantity = 100;
    
    Encoder encoder;
    byte buffer[512];
    auto enc_res = encoder.encode_event(bid_ev, buffer, sizeof(buffer), 1);
    VT_ASSERT(enc_res.ok());
    VT_ASSERT(enc_res.value() > 0);
    
    Decoder decoder;
    CanonicalEvent decoded_bid{};
    auto dec_res = decoder.decode_frame(buffer, enc_res.value(), decoded_bid, 1700000000123456999ULL);
    VT_ASSERT(dec_res.ok());
    VT_ASSERT(decoded_bid.event_type == EventType::Quote);
    VT_ASSERT(decoded_bid.side == Side::Bid);
    VT_ASSERT(decoded_bid.price_ticks == 550000);
    VT_ASSERT(decoded_bid.quantity == 100);
    VT_ASSERT(decoded_bid.instrument_id == 42);
    VT_ASSERT(decoded_bid.sequence == 101);
    
    // Test that ask quote preserves ask price and qty (Defect #9 regression test)
    CanonicalEvent ask_ev{};
    ask_ev.exchange_ts_ns = 1700000000223456789ULL;
    ask_ev.receive_ts_ns = 1700000000223456999ULL;
    ask_ev.sequence = 102;
    ask_ev.instrument_id = 42;
    ask_ev.event_type = EventType::Quote;
    ask_ev.side = Side::Ask;
    ask_ev.price_ticks = 551000;
    ask_ev.quantity = 250;
    
    enc_res = encoder.encode_event(ask_ev, buffer, sizeof(buffer), 1);
    VT_ASSERT(enc_res.ok());
    
    CanonicalEvent decoded_ask{};
    dec_res = decoder.decode_frame(buffer, enc_res.value(), decoded_ask, 1700000000223456999ULL);
    VT_ASSERT(dec_res.ok());
    VT_ASSERT(decoded_ask.event_type == EventType::Quote);
    VT_ASSERT(decoded_ask.side == Side::Ask);
    VT_ASSERT(decoded_ask.price_ticks == 551000);
    VT_ASSERT(decoded_ask.quantity == 250);
}

VT_TEST(protocol_tests, trade_roundtrip) {
    CanonicalEvent trade_ev{};
    trade_ev.exchange_ts_ns = 1700000000500000000ULL;
    trade_ev.receive_ts_ns = 1700000000500000100ULL;
    trade_ev.sequence = 200;
    trade_ev.instrument_id = 99;
    trade_ev.event_type = EventType::Trade;
    trade_ev.side = Side::Ask;
    trade_ev.price_ticks = -1200; // Negative price test
    trade_ev.quantity = 50;
    trade_ev.venue_id = 7;
    trade_ev.source_id = 3;
    trade_ev.trade_or_order_id = 987654321ULL;
    
    Encoder encoder;
    byte buffer[512];
    auto enc_res = encoder.encode_event(trade_ev, buffer, sizeof(buffer), 2);
    VT_ASSERT(enc_res.ok());
    
    Decoder decoder;
    CanonicalEvent decoded{};
    auto dec_res = decoder.decode_frame(buffer, enc_res.value(), decoded, trade_ev.receive_ts_ns);
    VT_ASSERT(dec_res.ok());
    VT_ASSERT(decoded.event_type == EventType::Trade);
    VT_ASSERT(decoded.side == Side::Ask);
    VT_ASSERT(decoded.price_ticks == -1200);
    VT_ASSERT(decoded.quantity == 50);
    VT_ASSERT(decoded.venue_id == 7);
    VT_ASSERT(decoded.source_id == 3);
    VT_ASSERT(decoded.trade_or_order_id == 987654321ULL);
}

VT_TEST(protocol_tests, crc_corruption_rejected) {
    CanonicalEvent ev{};
    ev.exchange_ts_ns = 1700000000000000000ULL;
    ev.sequence = 300;
    ev.instrument_id = 1;
    ev.event_type = EventType::Trade;
    ev.side = Side::Bid;
    ev.price_ticks = 100;
    ev.quantity = 10;
    
    Encoder encoder;
    byte buffer[512];
    auto enc_res = encoder.encode_event(ev, buffer, sizeof(buffer), 1);
    VT_ASSERT(enc_res.ok());
    
    // Corrupt one payload byte
    buffer[FrameHeader::Size + 2] ^= 0xFF;
    
    Decoder decoder;
    CanonicalEvent decoded{};
    auto dec_res = decoder.decode_frame(buffer, enc_res.value(), decoded);
    VT_ASSERT(!dec_res.ok());
    VT_ASSERT(dec_res.status().code() == StatusCode::InvalidChecksum);
}

VT_TEST(protocol_tests, sequence_non_monotonic_rejected) {
    CanonicalEvent ev1{};
    ev1.exchange_ts_ns = 1700000000000000000ULL;
    ev1.sequence = 500;
    ev1.instrument_id = 1;
    ev1.event_type = EventType::Trade;
    ev1.side = Side::Bid;
    ev1.price_ticks = 100;
    ev1.quantity = 10;
    
    Encoder encoder;
    byte buf1[512];
    auto enc1 = encoder.encode_event(ev1, buf1, sizeof(buf1), 1);
    VT_ASSERT(enc1.ok());
    
    Decoder decoder;
    CanonicalEvent dec1{};
    auto res1 = decoder.decode_frame(buf1, enc1.value(), dec1);
    VT_ASSERT(res1.ok());
    
    // Second event with sequence 400 <= 500
    CanonicalEvent ev2 = ev1;
    ev2.sequence = 400;
    byte buf2[512];
    auto enc2 = encoder.encode_event(ev2, buf2, sizeof(buf2), 1);
    VT_ASSERT(enc2.ok());
    
    CanonicalEvent dec2{};
    auto res2 = decoder.decode_frame(buf2, enc2.value(), dec2);
    VT_ASSERT(!res2.ok());
    VT_ASSERT(res2.status().code() == StatusCode::SequenceNotMonotonic);
}

VT_TEST(protocol_tests, sequence_zero_is_first_value_not_a_sentinel) {
    Encoder encoder;
    Decoder decoder;
    CanonicalEvent event{};
    event.event_type = EventType::Trade;
    event.side = Side::Bid;
    event.instrument_id = 7;
    event.price_ticks = 125;
    event.quantity = 3;
    byte buffer[512];
    CanonicalEvent decoded{};
    const auto check = [&](u64 sequence, bool valid) {
        event.sequence = sequence;
        auto encoded = encoder.encode_event(event, buffer, sizeof(buffer), 42);
        VT_ASSERT(encoded.ok());
        auto result = decoder.decode_frame(buffer, encoded.value(), decoded);
        VT_ASSERT(result.ok() == valid);
        if (valid) {
            VT_ASSERT(decoded.sequence == sequence);
            VT_ASSERT(decoder.last_sequence() == sequence);
            VT_ASSERT(decoder.last_session_id() == 42);
        } else {
            VT_ASSERT(result.status().code() == StatusCode::SequenceNotMonotonic);
        }
    };
    check(0, true);
    check(0, false);
    check(1, true);
    check(0, false);
    check(1, false);
    check(2, true);
    VT_ASSERT(decoder.frames_decoded() == 3);
    VT_ASSERT(decoder.decode_errors() == 3);
    decoder.reset();
    check(0, true);
    check(0, false);
}

VT_TEST(protocol_tests, rejected_frame_does_not_initialize_sequence) {
    Decoder decoder;
    Encoder encoder;
    CanonicalEvent event{};
    event.event_type = EventType::Trade;
    event.sequence = 100;
    event.side = Side::Bid;
    byte buffer[512];
    auto encoded = encoder.encode_event(event, buffer, sizeof(buffer), 42);
    VT_ASSERT(encoded.ok());
    buffer[FrameHeader::Size + 2] ^= 0xff;
    CanonicalEvent decoded{};
    auto result = decoder.decode_frame(buffer, encoded.value(), decoded);
    VT_ASSERT(!result.ok());
    VT_ASSERT(result.status().code() == StatusCode::InvalidChecksum);
    event.sequence = 0;
    encoded = encoder.encode_event(event, buffer, sizeof(buffer), 42);
    VT_ASSERT(encoded.ok());
    VT_ASSERT(decoder.decode_frame(buffer, encoded.value(), decoded).ok());
    VT_ASSERT(decoder.frames_decoded() == 1);
    VT_ASSERT(decoder.decode_errors() == 1);
}

VT_TEST(protocol_tests, control_frames_preserve_sequence_contract) {
    Decoder decoder;
    Encoder encoder;
    byte buffer[512];
    StreamMetadata metadata{};
    auto encoded = encoder.encode_metadata(metadata, buffer, sizeof(buffer), 42, 0);
    VT_ASSERT(encoded.ok());
    CanonicalEvent decoded{};
    VT_ASSERT(decoder.decode_frame(buffer, encoded.value(), decoded).ok());
    CanonicalEvent event{};
    event.event_type = EventType::Trade;
    event.side = Side::Bid;
    event.sequence = 0;
    encoded = encoder.encode_event(event, buffer, sizeof(buffer), 42);
    VT_ASSERT(encoded.ok());
    auto result = decoder.decode_frame(buffer, encoded.value(), decoded);
    VT_ASSERT(!result.ok());
    VT_ASSERT(result.status().code() == StatusCode::SequenceNotMonotonic);
    event.sequence = 1;
    encoded = encoder.encode_event(event, buffer, sizeof(buffer), 42);
    VT_ASSERT(encoded.ok());
    VT_ASSERT(decoder.decode_frame(buffer, encoded.value(), decoded).ok());
    encoded = encoder.encode_end_of_stream(buffer, sizeof(buffer), 42, 2, 0);
    VT_ASSERT(encoded.ok());
    VT_ASSERT(decoder.decode_frame(buffer, encoded.value(), decoded).ok());
    event.sequence = 2;
    encoded = encoder.encode_event(event, buffer, sizeof(buffer), 42);
    VT_ASSERT(encoded.ok());
    result = decoder.decode_frame(buffer, encoded.value(), decoded);
    VT_ASSERT(!result.ok());
    VT_ASSERT(result.status().code() == StatusCode::SequenceNotMonotonic);
}

VT_TEST(protocol_tests, rejected_payload_preserves_previous_event_and_sequence) {
    Decoder decoder;
    Encoder encoder;
    byte buffer[512];
    auto input = event::make_trade(100, 101, 7, 42, Side::Ask, 1234, 9, 88, 2, 3);
    auto encoded = encoder.encode_event(input, buffer, sizeof(buffer), 12);
    VT_ASSERT(encoded.ok());
    CanonicalEvent output{};
    VT_ASSERT(decoder.decode_frame(buffer, encoded.value(), output, 101).ok());
    const auto previous = output;
    const auto unchanged = [&] {
        VT_ASSERT(output.exchange_ts_ns == previous.exchange_ts_ns);
        VT_ASSERT(output.receive_ts_ns == previous.receive_ts_ns);
        VT_ASSERT(output.sequence == previous.sequence);
        VT_ASSERT(output.instrument_id == previous.instrument_id);
        VT_ASSERT(output.event_type == previous.event_type);
        VT_ASSERT(output.side == previous.side);
        VT_ASSERT(output.flags == previous.flags);
        VT_ASSERT(output.price_ticks == previous.price_ticks);
        VT_ASSERT(output.quantity == previous.quantity);
        VT_ASSERT(output.venue_id == previous.venue_id);
        VT_ASSERT(output.source_id == previous.source_id);
        VT_ASSERT(output.trade_or_order_id == previous.trade_or_order_id);
        VT_ASSERT(decoder.last_sequence() == 7);
        VT_ASSERT(decoder.last_session_id() == 12);
        VT_ASSERT(decoder.frames_decoded() == 1);
    };
    for (auto type : {MessageType::Quote, MessageType::Trade, MessageType::BookDelta,
                      MessageType::Status, MessageType::Heartbeat}) {
        Frame::write_frame(buffer, type, 0, 29, 8, 222, nullptr, 0);
        auto rejected = decoder.decode_frame(buffer, FrameHeader::Size, output, 333);
        VT_ASSERT(!rejected.ok());
        VT_ASSERT(rejected.status().code() == StatusCode::InvalidPayload);
        unchanged();
    }
    // A complete CRC-valid payload can still fail semantic validation.
    input.sequence = 8;
    input.instrument_id = Limits::MaxInstruments;
    encoded = encoder.encode_event(input, buffer, sizeof(buffer), 29);
    VT_ASSERT(encoded.ok());
    auto rejected = decoder.decode_frame(buffer, encoded.value(), output, 333);
    VT_ASSERT(!rejected.ok());
    VT_ASSERT(rejected.status().code() == StatusCode::InvalidPayload);
    unchanged();
    input.instrument_id = 43;
    encoded = encoder.encode_event(input, buffer, sizeof(buffer), 29);
    VT_ASSERT(encoded.ok());
    VT_ASSERT(decoder.decode_frame(buffer, encoded.value(), output, 333).ok());
    VT_ASSERT(output.sequence == 8);
    VT_ASSERT(output.instrument_id == 43);
    VT_ASSERT(decoder.last_session_id() == 29);
    VT_ASSERT(decoder.frames_decoded() == 2);
    VT_ASSERT(decoder.decode_errors() == 6);
}

VT_TEST(protocol_tests, quote_rejects_unrecognized_wire_side) {
    Decoder decoder;
    QuotePayload quote{};
    quote.exchange_ts_ns = 100;
    quote.instrument_id = 42;
    quote.bid_price_ticks = 1234;
    quote.bid_quantity = 9;
    quote.ask_price_ticks = 1235;
    quote.ask_quantity = 12;
    byte payload[QuotePayload::Size];
    byte frame[512];
    CanonicalEvent output{};
    for (u8 invalid : {u8(2), u8(127), u8(255)}) {
        quote.side = invalid;
        quote.write_to(payload);
        Frame::write_frame(frame, MessageType::Quote, 0, 12, 1, 101, payload, QuotePayload::Size);
        auto result = decoder.decode_frame(frame, FrameHeader::Size + QuotePayload::Size, output);
        VT_ASSERT(!result.ok());
        VT_ASSERT(result.status().code() == StatusCode::InvalidPayload);
        VT_ASSERT(decoder.frames_decoded() == 0);
    }
    for (u8 valid : {u8(0), u8(1)}) {
        quote.side = valid;
        quote.write_to(payload);
        Frame::write_frame(frame, MessageType::Quote, 0, 12, u64(valid + 1), 101, payload, QuotePayload::Size);
        auto result = decoder.decode_frame(frame, FrameHeader::Size + QuotePayload::Size, output);
        VT_ASSERT(result.ok());
        VT_ASSERT(output.side == static_cast<Side>(valid));
        VT_ASSERT(output.price_ticks == (valid == 0 ? 1234 : 1235));
        VT_ASSERT(output.quantity == (valid == 0 ? 9 : 12));
    }
    VT_ASSERT(decoder.decode_errors() == 3);
}

VT_TEST(protocol_tests, heartbeat_enforces_canonical_timestamp_bounds) {
    Decoder decoder;
    byte payload[HeartbeatPayload::Size];
    byte frame[512];
    CanonicalEvent output{};
    const auto decode = [&](u64 exchange, u64 sent, u64 received, u64 sequence) {
        HeartbeatPayload hb{};
        hb.exchange_ts_ns = exchange;
        hb.write_to(payload);
        Frame::write_frame(frame, MessageType::Heartbeat, 0, 12, sequence, sent, payload, HeartbeatPayload::Size);
        return decoder.decode_frame(frame, FrameHeader::Size + HeartbeatPayload::Size, output, received);
    };
    const u64 bound = Limits::MaxTimestamp;
    for (auto invalid : {0, 1, 2}) {
        auto result = decode(invalid == 0 ? bound + 1 : bound,
                             invalid == 1 ? bound + 1 : bound,
                             invalid == 2 ? bound + 1 : 0, 1);
        VT_ASSERT(!result.ok());
        VT_ASSERT(result.status().code() == StatusCode::InvalidTimestamp);
        VT_ASSERT(decoder.frames_decoded() == 0);
    }
    VT_ASSERT(decode(bound, bound, 0, 1).ok());
    VT_ASSERT(output.exchange_ts_ns == bound && output.receive_ts_ns == bound);
    VT_ASSERT(output.event_type == EventType::Heartbeat);
    VT_ASSERT(decode(bound, bound, bound, 2).ok());
    VT_ASSERT(decoder.frames_decoded() == 2);
    VT_ASSERT(decoder.decode_errors() == 3);
}

VT_TEST(protocol_tests, book_delta_encoder_initializes_entire_wire_payload) {
    Encoder encoder;
    byte first[512];
    byte second[512];
    std::memset(first, 0xA5, sizeof(first));
    std::memset(second, 0x5A, sizeof(second));
    auto input = event::make_trade(100, 101, 7, 42, Side::Ask, 1234, 9, 88, 2, 3);
    input.event_type = EventType::BookDelta;
    auto one = encoder.encode_event(input, first, sizeof(first), 12);
    auto two = encoder.encode_event(input, second, sizeof(second), 12);
    VT_ASSERT(one.ok() && two.ok());
    VT_ASSERT(one.value() == FrameHeader::Size + BookDeltaPayload::Size);
    VT_ASSERT(two.value() == one.value());
    for (usize i = 44; i < BookDeltaPayload::Size; ++i) {
        VT_ASSERT(first[FrameHeader::Size + i] == 0);
        VT_ASSERT(second[FrameHeader::Size + i] == 0);
    }
    VT_ASSERT(std::memcmp(first, second, one.value()) == 0);
    // Output outside the encoded frame is not overwritten.
    VT_ASSERT(first[one.value()] == 0xA5);
    VT_ASSERT(second[two.value()] == 0x5A);
}

VT_TEST(protocol_tests, fixed_payload_shapes_reject_malformed_control_and_data_frames) {
    Decoder decoder;
    Encoder encoder;
    byte frame[512];
    byte payload[128]{};
    CanonicalEvent output{};
    auto event = vectortick::event::make_trade(100, 101, 7, 42, Side::Ask, 1234, 9, 88, 2, 3);
    auto initial = encoder.encode_event(event, frame, sizeof(frame), 12);
    VT_ASSERT(initial.ok());
    VT_ASSERT(decoder.decode_frame(frame, initial.value(), output).ok());
    const auto previous = output;
    const auto reject = [&](MessageType type, u16 flags, u32 len) {
        Frame::write_frame(frame, type, flags, 29, 8, 222, payload, len);
        auto result = decoder.decode_frame(frame, FrameHeader::Size + len, output);
        VT_ASSERT(!result.ok());
        VT_ASSERT(result.status().code() == StatusCode::InvalidPayload);
        VT_ASSERT(output.event_type == previous.event_type);
        VT_ASSERT(output.sequence == previous.sequence);
        VT_ASSERT(output.price_ticks == previous.price_ticks);
        VT_ASSERT(decoder.last_sequence() == 7);
        VT_ASSERT(decoder.last_session_id() == 12);
        VT_ASSERT(decoder.frames_decoded() == 1);
    };
    reject(MessageType::StreamMetadata, 0, 0);
    reject(MessageType::StreamMetadata, 0, static_cast<u32>(StreamMetadata::Size - 1));
    reject(MessageType::StreamMetadata, 0, static_cast<u32>(StreamMetadata::Size + 1));
    reject(MessageType::EndOfStream, 0, 1);
    reject(MessageType::Quote, 0, static_cast<u32>(QuotePayload::Size + 1));
    reject(MessageType::Trade, 0, static_cast<u32>(TradePayload::Size + 1));
    reject(MessageType::BookDelta, 0, static_cast<u32>(BookDeltaPayload::Size + 1));
    reject(MessageType::Status, 0, static_cast<u32>(StatusPayload::Size + 1));
    reject(MessageType::Heartbeat, 0, static_cast<u32>(HeartbeatPayload::Size + 1));
    reject(MessageType::Heartbeat, MessageFlags::Compressed, static_cast<u32>(HeartbeatPayload::Size));
    payload[30] = 3;
    reject(MessageType::StreamMetadata, 0, static_cast<u32>(StreamMetadata::Size));
    payload[30] = 2;
    payload[31] = 1;
    reject(MessageType::StreamMetadata, 0, static_cast<u32>(StreamMetadata::Size));
    payload[31] = 0;
    Frame::write_frame(frame, MessageType::StreamMetadata, 0, 29, 8, 222, payload,
                       static_cast<u32>(StreamMetadata::Size));
    VT_ASSERT(decoder.decode_frame(frame, FrameHeader::Size + StreamMetadata::Size, output).ok());
    VT_ASSERT(output.event_type == EventType::Invalid);
    VT_ASSERT(decoder.last_session_id() == 29);
    VT_ASSERT(decoder.last_sequence() == 8);
    VT_ASSERT(decoder.decode_errors() == 12);
    VT_ASSERT(decoder.frames_decoded() == 2);
}
