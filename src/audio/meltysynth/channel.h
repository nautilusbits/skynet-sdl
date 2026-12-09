#pragma once

// Port of MeltySynth 2.4.1 (C#, MIT, Copyright (C) 2021 Nobuaki Tanaka;
// THIRD-PARTY-NOTICES.txt): Channel, one MIDI channel's controllers.

#include <cstdint>

namespace skynet::audio::meltysynth {

enum class ChannelKind { Melodic, Percussion };

class Channel {
public:
    explicit Channel(ChannelKind kind) : kind_(kind) { reset(); }

    void reset();
    void reset_controllers();

    void set_bank(int value);
    void set_patch(int value) { patch_ = value; }
    void set_modulation_coarse(int v) { modulation_ = coarse(modulation_, v); }
    void set_modulation_fine(int v) { modulation_ = fine(modulation_, v); }
    void set_volume_coarse(int v) { volume_ = coarse(volume_, v); }
    void set_volume_fine(int v) { volume_ = fine(volume_, v); }
    void set_pan_coarse(int v) { pan_ = coarse(pan_, v); }
    void set_pan_fine(int v) { pan_ = fine(pan_, v); }
    void set_expression_coarse(int v) { expression_ = coarse(expression_, v); }
    void set_expression_fine(int v) { expression_ = fine(expression_, v); }
    void set_hold_pedal(int v) { hold_pedal_ = v >= 64; }
    void set_reverb_send(int v) { reverb_send_ = static_cast<std::uint8_t>(v); }
    void set_chorus_send(int v) { chorus_send_ = static_cast<std::uint8_t>(v); }
    void set_rpn_coarse(int v) { rpn_ = coarse(rpn_, v); }
    void set_rpn_fine(int v) { rpn_ = fine(rpn_, v); }
    void data_entry_coarse(int value);
    void data_entry_fine(int value);
    void set_pitch_bend(int value1, int value2);

    int bank_number() const { return bank_; }
    int patch_number() const { return patch_; }

    float modulation() const { return (50.0f / 16383.0f) * modulation_; }
    float volume() const { return (1.0f / 16383.0f) * volume_; }
    float pan() const { return (100.0f / 16383.0f) * pan_ - 50.0f; }
    float expression() const { return (1.0f / 16383.0f) * expression_; }
    bool hold_pedal() const { return hold_pedal_; }
    float reverb_send() const { return (1.0f / 127.0f) * reverb_send_; }
    float chorus_send() const { return (1.0f / 127.0f) * chorus_send_; }
    float pitch_bend_range() const {
        return static_cast<float>(bend_range_ >> 7) +
               0.01f * static_cast<float>(bend_range_ & 0x7F);
    }
    float tune() const {
        return static_cast<float>(coarse_tune_) +
               (1.0f / 8192.0f) * static_cast<float>(fine_tune_ - 8192);
    }
    float pitch_bend() const { return pitch_bend_range() * pitch_bend_; }

private:
    /// The 14-bit value with its high 7 bits set.
    static std::int16_t coarse(std::int16_t now, int v) {
        return static_cast<std::int16_t>((now & 0x7F) | shift7(v));
    }
    /// v << 7 as C# computes it, wrapping (a negative v is no UB).
    static int shift7(int v) {
        return static_cast<int>(static_cast<unsigned>(v) << 7);
    }
    /// The 14-bit value with its low 7 bits set.
    static std::int16_t fine(std::int16_t now, int v) {
        return static_cast<std::int16_t>((now & 0xFF80) | v);
    }

    ChannelKind kind_;
    int bank_ = 0;
    int patch_ = 0;
    std::int16_t modulation_ = 0;
    std::int16_t volume_ = 0;
    std::int16_t pan_ = 0;
    std::int16_t expression_ = 0;
    bool hold_pedal_ = false;
    std::uint8_t reverb_send_ = 0;
    std::uint8_t chorus_send_ = 0;
    std::int16_t rpn_ = 0;
    std::int16_t bend_range_ = 0;
    std::int16_t coarse_tune_ = 0;
    std::int16_t fine_tune_ = 0;
    float pitch_bend_ = 0.0f;
};

inline void Channel::reset() {
    bank_ = kind_ == ChannelKind::Percussion ? 128 : 0;
    patch_ = 0;
    modulation_ = 0;
    volume_ = 100 << 7;
    pan_ = 64 << 7;
    expression_ = 127 << 7;
    hold_pedal_ = false;
    reverb_send_ = 40;
    chorus_send_ = 0;
    rpn_ = -1;
    bend_range_ = 2 << 7;
    coarse_tune_ = 0;
    fine_tune_ = 8192;
    pitch_bend_ = 0.0f;
}

inline void Channel::reset_controllers() {
    modulation_ = 0;
    expression_ = 127 << 7;
    hold_pedal_ = false;
    rpn_ = -1;
    pitch_bend_ = 0.0f;
}

inline void Channel::set_bank(int value) {
    bank_ = value;
    if (kind_ == ChannelKind::Percussion) {
        bank_ += 128;
    }
}

inline void Channel::data_entry_coarse(int value) {
    switch (rpn_) {
        case 0:
            bend_range_ = coarse(bend_range_, value);
            return;
        case 1:
            fine_tune_ = coarse(fine_tune_, value);
            return;
        case 2:
            coarse_tune_ = static_cast<std::int16_t>(value - 64);
            return;
        default:
            return;
    }
}

inline void Channel::data_entry_fine(int value) {
    switch (rpn_) {
        case 0:
            bend_range_ = fine(bend_range_, value);
            return;
        case 1:
            fine_tune_ = fine(fine_tune_, value);
            return;
        default:
            return;
    }
}

inline void Channel::set_pitch_bend(int value1, int value2) {
    pitch_bend_ = (1.0f / 8192.0f) *
                  static_cast<float>((value1 | shift7(value2)) - 8192);
}

}  // namespace skynet::audio::meltysynth
