// Copyright 2026 OpenArm-KER-DEGO contributors
// SPDX-License-Identifier: Apache-2.0
// 一部は enactic/openarm_ker_firmware（Copyright 2026 Enactic, Inc.、Apache-2.0）から移植した
//
// PC との通信の形（上流の M5/src/USBStream.cpp と同じ）。項目 status・usb_mv・enc_mv を足した。
// PC 側のライブラリは PING の返事の項目の一覧を読むので、足しても今のソフトで受けられる。
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>

#include "chain.h"

namespace ker {

enum : uint8_t { CMD_PING = 0, CMD_STANDBY = 1, CMD_STREAM = 2, CMD_ZERO_ALL = 3, CMD_ZERO_MASK = 4 };

// status の中身
enum : uint16_t {
    ST_JUMP = 1 << 0,           // JUMP STOP で止まった（関節は ST_JUMP_JOINT）
    ST_ENC_OVERCURRENT = 1 << 1,
    ST_USB_LOW = 1 << 2,        // USB の 5 V が低い
    ST_ENC_LOW = 1 << 3,        // エンコーダの 5 V が低い
    ST_JUMP_JOINT_SHIFT = 4,    // 4〜7：関節（0〜15）
    ST_RESET_SHIFT = 8,         // 8〜10：リセットの理由（ResetReason）
    ST_NO_ZERO = 1 << 11,       // 零点が保存されていない
};
enum class ResetReason : uint8_t { PowerOn = 0, Brownout = 1, Watchdog = 2, ResetPin = 3, Other = 4 };

#pragma pack(push, 1)
struct Frame {
    uint8_t header[2];
    uint32_t timestamp;
    float angles[NUM_JOINTS];
    uint16_t error_mask;
    uint32_t seq;
    uint16_t status;
    uint16_t usb_mv, enc_mv;
    uint8_t checksum;
};
struct FieldDesc {
    char key[16];
    uint8_t type, count;
};
struct PingReply {
    uint8_t header[2];
    char fw[16], hw[16], updated[12];
    uint8_t field_count;
    FieldDesc fields[7];
    struct {
        float angle;
        uint8_t ok;
    } joints[NUM_JOINTS];
};
#pragma pack(pop)
static_assert(sizeof(Frame) == 83 && sizeof(PingReply) == 253);

inline void seal(Frame& f) {
    f.header[0] = 0xA5;
    f.header[1] = 0x5A;
    const uint8_t* p = reinterpret_cast<const uint8_t*>(&f);
    uint8_t cs = 0;
    for (size_t i = 2; i < sizeof(Frame) - 1; i++) cs ^= p[i];
    f.checksum = cs;
}

inline PingReply make_ping_reply(const char* fw, const char* hw, const char* updated) {
    enum { U32 = 0, U16 = 1, F32 = 5 };
    static constexpr struct { const char* key; uint8_t type, count; } F[7] = {
        {"timestamp", U32, 1}, {"angles", F32, NUM_JOINTS}, {"error_mask", U16, 1}, {"seq", U32, 1},
        {"status", U16, 1},    {"usb_mv", U16, 1},          {"enc_mv", U16, 1}};
    PingReply r;
    std::memset(&r, 0, sizeof r);
    r.header[0] = 0xA5;
    r.header[1] = 0x50;
    std::strncpy(r.fw, fw, sizeof r.fw);
    std::strncpy(r.hw, hw, sizeof r.hw);
    std::strncpy(r.updated, updated, sizeof r.updated);
    r.field_count = 7;
    for (int i = 0; i < 7; i++) {
        std::strncpy(r.fields[i].key, F[i].key, sizeof r.fields[i].key);
        r.fields[i].type = F[i].type;
        r.fields[i].count = F[i].count;
    }
    return r;
}

// 命令を1バイトずつ読む。続けて届いた命令（STANDBY のすぐあとの PING など）も落とさない
template <class Fn>  // void(uint8_t cmd, uint16_t mask)
class CommandParser {
public:
    explicit CommandParser(Fn fn) : fn_(fn) {}
    void feed(const uint8_t* p, size_t n) {
        for (size_t i = 0; i < n; i++) {
            if (need_) {
                mask_ = uint16_t(mask_ << 8 | p[i]);
                if (--need_ == 0) fn_(CMD_ZERO_MASK, mask_);
            } else if (p[i] == CMD_ZERO_MASK) {
                need_ = 2;
                mask_ = 0;
            } else if (p[i] < CMD_ZERO_MASK) {
                fn_(p[i], 0);
            }
        }
        // 1回の転送に収まらない命令はない。途中までの命令は捨てる
        need_ = 0;
    }

private:
    Fn fn_;
    int need_ = 0;
    uint16_t mask_ = 0;
};

}  // namespace ker
