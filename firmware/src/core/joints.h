// Copyright 2026 OpenArm-KER-DEGO contributors
// SPDX-License-Identifier: Apache-2.0
// 一部は enactic/openarm_ker_firmware（Copyright 2026 Enactic, Inc.、Apache-2.0）から移植した
//
// 角度の計算、返事のない関節、JUMP STOP、STANDBY／STREAM の状態。
// 決まりは docs/switch-led.md。
#pragma once
#include <cmath>
#include <cstdint>

#include "chain.h"

namespace ker {

constexpr float MARGIN_DEG = 25.0f;
constexpr float JUMP_THRESHOLD_DEG = 30.0f;
constexpr int JUMP_CONFIRM_FRAMES = 20;
constexpr uint32_t SILENT_US = 100000;      // これだけ返事がなければ error_mask を立てる
constexpr float RETURN_DEG_PER_S = 30.0f;   // 返事が戻ったとき、今の角度へ近づける速さ
constexpr uint16_t ALL_JOINTS = 0xFFFF;

// 上流の M5/include/Common.h の ENCODER_CONFIG と同じ値
struct JointConfig {
    bool invert;
    float mech_min, mech_max, offset;
    bool skip_jump;
};
constexpr JointConfig JOINTS[NUM_JOINTS] = {
    {false, -80.00f, 160.00f, 0.0f, false},    // 1  右 J1
    {true, -10.00f, 160.00f, 0.0f, false},     // 2  右 J2
    {false, -90.00f, 90.00f, -90.0f, false},   // 3  右 J3
    {true, 0.00f, 140.00f, 134.95f, false},    // 4  右 J4
    {false, -90.00f, 90.00f, 0.0f, false},     // 5  右 J5
    {true, -45.00f, 45.00f, 44.95f, false},    // 6  右 J6
    {true, -90.00f, 90.00f, 0.00f, false},     // 7  右 J7
    {false, -90.00f, 5.73f, 0.00f, true},      // 8  右 グリッパ
    {false, -160.00f, 80.00f, -20.92f, false}, // 9  左 J1
    {true, -160.00f, 10.00f, 0.00f, false},    // 10 左 J2
    {false, -90.00f, 90.00f, 73.41f, false},   // 11 左 J3
    {false, 0.00f, 140.00f, 126.75f, false},   // 12 左 J4
    {false, -90.00f, 90.00f, -26.47f, false},  // 13 左 J5
    {true, -45.00f, 45.00f, -39.83f, false},   // 14 左 J6
    {true, -90.00f, 90.00f, 0.00f, false},     // 15 左 J7
    {false, -5.73f, 60.00f, 0.00f, true},      // 16 左 グリッパ
};

inline float raw_to_sensor_deg(uint32_t raw, bool invert) {
    const float deg = float(raw) / float(1u << 21) * 360.0f;
    return invert ? 360.0f - std::fmod(deg, 360.0f) : deg;
}

// 1つの関節の角度（上流の AngleProcessor ＋ 初めの ±360° の直し）
class JointAngle {
public:
    float update(uint32_t raw, const JointConfig& c, float zero) {
        const float deg = raw_to_sensor_deg(raw, c.invert);
        if (!inited_) {
            unwrapped_ = wrap(deg - zero);
            inited_ = true;
        } else {
            unwrapped_ += wrap(deg - last_);
        }
        last_ = deg;
        float a = unwrapped_ + c.offset;
        if (a > c.mech_max + MARGIN_DEG) a -= 360.0f;
        else if (a < c.mech_min - MARGIN_DEG) a += 360.0f;
        return a;
    }
    void reset() { inited_ = false; }

private:
    static float wrap(float d) {
        if (d > 180.0f) d -= 360.0f;
        if (d < -180.0f) d += 360.0f;
        return d;
    }
    float last_ = 0, unwrapped_ = 0;
    bool inited_ = false;
};

enum class Mode { Standby, Stream };

class Joints {
public:
    void set_zeros(const float* z) {
        for (int i = 0; i < NUM_JOINTS; i++) {
            zero_[i] = z[i];
            j_[i].angle.reset();
            j_[i].seen = false;
        }
    }
    const float* zeros() const { return zero_; }

    // 今の値を零点にする。先に STANDBY に入る（送っている角度が跳ぶのを防ぐ）。
    // 返事のない関節は変えない。変えた関節を返す
    uint16_t zero(uint16_t mask) {
        stop();
        mask &= uint16_t(~error_mask_);
        for (int i = 0; i < NUM_JOINTS; i++) {
            if (!(mask >> i & 1)) continue;
            zero_[i] = raw_to_sensor_deg(j_[i].raw, JOINTS[i].invert);
            j_[i].angle.reset();
            j_[i].measured = j_[i].out = j_[i].angle.update(j_[i].raw, JOINTS[i], zero_[i]);
        }
        return mask;
    }

    void start() {
        if (mode_ == Mode::Stream) {
            clear_jump();
            for (auto& j : j_) j.jump = 0;
            return;
        }
        clear_jump();
        for (int i = 0; i < NUM_JOINTS; i++) {
            Joint& j = j_[i];
            j.jump = 0;
            // 止まっている間は比べる相手がないので、今の角度から始める
            if (j.seen && !(error_mask_ >> i & 1)) j.out = j.measured;
        }
        mode_ = Mode::Stream;
    }
    void stop() { mode_ = Mode::Standby; }
    void clear_jump() { jump_joint_ = -1; }

    // エンコーダの電源を入れた直後は、返事がなくても LED で知らせない（error_mask は立てる）
    void grace_until(uint32_t us) { grace_ = us; in_grace_ = true; }

    void update(const BusReading& r) {
        const uint32_t now = r.start_us;
        const float dt = have_last_ ? float(now - last_us_) * 1e-6f : 0.0f;
        last_us_ = now;
        have_last_ = true;
        if (in_grace_ && int32_t(now - grace_) >= 0) in_grace_ = false;
        for (int i = 0; i < NUM_JOINTS; i++) step(i, r, now, dt);
        if (tripped_ >= 0) {
            jump_joint_ = tripped_;
            tripped_ = -1;
            mode_ = Mode::Standby;
            just_jumped_ = true;
        }
    }

    Mode mode() const { return mode_; }
    float angle(int i) const { return j_[i].out; }
    uint16_t error_mask() const { return error_mask_; }
    // LED で知らせる、今返事がない関節（戻って近づいている途中と、電源を入れた直後を除く）
    uint16_t silent_mask() const { return in_grace_ ? 0 : silent_mask_; }
    int jump_joint() const { return jump_joint_; }  // 0〜15、なければ -1
    // JUMP STOP に入った直後に1度だけ true（PC に理由を伝える最後の1枚を送るため）
    bool take_just_jumped() {
        const bool v = just_jumped_;
        just_jumped_ = false;
        return v;
    }

private:
    struct Joint {
        JointAngle angle;
        uint32_t raw = 0;
        uint32_t seen_us = 0;
        float measured = 0, out = 0;
        int jump = 0;
        bool seen = false;
    };

    void step(int i, const BusReading& r, uint32_t now, float dt) {
        Joint& j = j_[i];
        const uint16_t bit = uint16_t(1u << i);
        if (!(r.responded & bit)) {
            // out はそのまま（最後の正しい角度を送り続ける）
            if (!j.seen || now - j.seen_us >= SILENT_US) {
                error_mask_ |= bit;
                silent_mask_ |= bit;
            }
            return;
        }
        const bool returning = error_mask_ & bit;
        j.raw = r.raw[i];
        j.measured = j.angle.update(j.raw, JOINTS[i], zero_[i]);
        j.seen = true;
        j.seen_us = now;
        silent_mask_ &= uint16_t(~bit);

        if (mode_ == Mode::Standby) {
            j.out = j.measured;
            j.jump = 0;
            error_mask_ &= uint16_t(~bit);
            return;
        }
        const float diff = j.measured - j.out;
        // 起動してから初めて返事があった関節は out が 0° なので、差が大きければここで止まる
        if (std::fabs(diff) >= JUMP_THRESHOLD_DEG && (!JOINTS[i].skip_jump || returning)) {
            if (++j.jump >= JUMP_CONFIRM_FRAMES && tripped_ < 0) tripped_ = i;
            return;  // 前の値のまま送る
        }
        j.jump = 0;
        if (returning) {
            const float limit = RETURN_DEG_PER_S * dt;
            if (std::fabs(diff) > limit) {
                j.out += diff > 0 ? limit : -limit;
                return;
            }
            error_mask_ &= uint16_t(~bit);
        }
        j.out = j.measured;
    }

    Joint j_[NUM_JOINTS];
    float zero_[NUM_JOINTS]{};
    Mode mode_ = Mode::Standby;
    uint16_t error_mask_ = ALL_JOINTS;  // 返事を聞くまでは、返事なし
    uint16_t silent_mask_ = ALL_JOINTS;
    int jump_joint_ = -1, tripped_ = -1;
    bool just_jumped_ = false, have_last_ = false, in_grace_ = false;
    uint32_t last_us_ = 0, grace_ = 0;
};

}  // namespace ker
