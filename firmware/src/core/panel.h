// Copyright 2026 OpenArm-KER-DEGO contributors
// SPDX-License-Identifier: Apache-2.0
//
// LED とボタンの挙動（docs/switch-led.md）。時刻はすべてミリ秒。
#pragma once
#include <cstdint>

namespace ker {

struct Lamps {
    bool link, err;
};

struct LampInput {
    bool usb_mounted, streaming, host_reading;
    bool power_fault, jump, silent, bad_reset;
};

inline Lamps lamps(const LampInput& s, uint32_t ms) {
    const bool fast = ms / 100 % 2 == 0;  // 1 秒に5回
    // n 回ずつの点滅：150 ms の点灯と消灯を n 回、そのあと休む（1.5 秒で一回り）
    const auto burst = [ms](uint32_t n) {
        const uint32_t t = ms % 1500;
        return t < n * 300 && t % 300 < 150;
    };
    Lamps l{};
    if (s.usb_mounted) l.link = s.streaming ? (s.host_reading || fast) : ms % 1000 < 500;
    if (s.power_fault) l.err = burst(2);
    else if (s.jump) l.err = true;
    else if (s.silent) l.err = fast;
    else if (s.bad_reset) l.err = burst(3);
    return l;
}

// 異常の関節を示す：長い点灯が腕（1：右、2：左）、短い点灯が関節（1〜8）
class JointBlinker {
public:
    void start(uint16_t mask, uint32_t ms) {
        mask_ = mask;
        joint_ = -1;
        next_joint(ms + 500);
    }
    void cancel() { joint_ = 16; }
    bool active() const { return joint_ >= 0 && joint_ < 16; }

    // active() の間だけ呼ぶ。赤の LED を返す
    bool tick(uint32_t ms) {
        if (int32_t(ms - t0_) < 0) return false;
        uint32_t t = ms - t0_;
        const uint32_t arm = joint_ < 8 ? 1 : 2, num = uint32_t(joint_ % 8 + 1);
        if (t < arm * 900) return t % 900 < 600;
        t -= arm * 900;
        if (t < num * 400) return t % 400 < 200;
        next_joint(ms + 1000);
        return false;
    }

private:
    void next_joint(uint32_t t0) {
        t0_ = t0;
        while (++joint_ < 16 && !(mask_ >> joint_ & 1)) {
        }
    }
    uint16_t mask_ = 0;
    int joint_ = 16;
    uint32_t t0_ = 0;
};

enum class ButtonEvent { None, Short, Long };

class Button {
public:
    // pressed：押されているか。enabled：STANDBY か（STREAM の間に触れた押しは、離すまで無視する）
    ButtonEvent update(bool pressed, bool enabled, uint32_t ms) {
        if (!pressed) armed_ = true;  // 起動したときに押されていたら、離すまで無視する
        if (pressed != raw_) {
            raw_ = pressed;
            edge_ = ms;
        }
        if (!enabled) ignore_ = true;
        if (!raw_ && !down_) ignore_ = !enabled;
        if (ms - edge_ < DEBOUNCE_MS || raw_ == down_) return ButtonEvent::None;
        if (raw_) {
            if (!armed_) return ButtonEvent::None;
            down_ = true;
            since_ = edge_;
            return ButtonEvent::None;
        }
        down_ = false;
        const uint32_t held = edge_ - since_;
        const bool ignored = ignore_;
        ignore_ = !enabled;
        if (ignored) return ButtonEvent::None;
        if (held >= LONG_MS) return ButtonEvent::Long;
        return held <= SHORT_MS ? ButtonEvent::Short : ButtonEvent::None;
    }
    bool long_ready(uint32_t ms) const { return down_ && !ignore_ && ms - since_ >= LONG_MS; }

private:
    static constexpr uint32_t DEBOUNCE_MS = 50, SHORT_MS = 1000, LONG_MS = 3000;
    bool raw_ = false, down_ = false, armed_ = false, ignore_ = false;
    uint32_t edge_ = 0, since_ = 0;
};

}  // namespace ker
