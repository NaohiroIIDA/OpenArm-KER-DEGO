// Copyright 2026 OpenArm-KER-DEGO contributors
// SPDX-License-Identifier: Apache-2.0
// 一部は enactic/openarm_ker_firmware（Copyright 2026 Enactic, Inc.、Apache-2.0）から移植した
//
// 数珠つなぎ（RS-485、2 Mbps）の読み取り。ハードに触らないので PC でも試験できる。
//
// 子（ID n）は、ID n-1・cmd 2 のパケットを聞くと自分の角度を返す（上流の encoder/src/main.cpp）。
// 親は ID 0 を送って始める。上流と違い、返事のない子がいたら、その子の代わりに親が
// 「ID n・cmd 2」を送り、n+1 から先を続けて読む（1枚が黙っても、その先を失わない）。
// パケットにチェックサムがないので、返事と重ならないよう GAP_US 待ってから送る。
#pragma once
#include <cstdint>

namespace ker {

constexpr int NUM_JOINTS = 16;
constexpr uint8_t CMD_CHAIN = 2;

struct Packet {
    uint8_t bytes[4];
};

inline Packet make_packet(uint8_t id, uint8_t cmd, uint32_t data = 0) {
    return {{uint8_t(0x80 | ((id & 0x1F) << 2) | (cmd & 0x03)), uint8_t(data & 0x7F),
             uint8_t((data >> 7) & 0x7F), uint8_t((data >> 14) & 0x7F)}};
}

struct BusReading {
    uint32_t start_us = 0;      // 読み始めた時刻
    uint32_t raw[NUM_JOINTS]{}; // 21 ビットの角度
    uint16_t responded = 0;     // この回に返事のあった関節
};

class ChainReader {
public:
    static constexpr uint32_t GAP_US = 300;  // これだけ静かなら、次の子は黙っているとみなす

    // 1回の読み取りを始める。返り値のパケットを送り、送り終えたら sent() を呼ぶ
    Packet start(uint32_t now) {
        reading_ = {};
        reading_.start_us = now;
        expect_ = 1;
        pos_ = 0;
        active_ = true;
        last_us_ = now;
        return make_packet(0, CMD_CHAIN);
    }

    void sent(uint32_t now) { last_us_ = now; }

    void on_byte(uint8_t b, uint32_t now) {
        if (!active_) return;
        last_us_ = now;
        if (b & 0x80) {  // 先頭のバイトは、途中でも必ず読み直しの始まり
            buf_[0] = b;
            pos_ = 1;
            return;
        }
        if (pos_ == 0) return;
        buf_[pos_++] = b;
        if (pos_ < 4) return;
        pos_ = 0;
        const int id = (buf_[0] & 0x7C) >> 2;
        // 待っている番号の返事だけを受け取る（化けた番号で別の関節を書き換えない）
        if (id != expect_ || (buf_[0] & 0x03) != CMD_CHAIN) return;
        reading_.raw[id - 1] = uint32_t(buf_[1]) | uint32_t(buf_[2]) << 7 | uint32_t(buf_[3]) << 14;
        reading_.responded |= uint16_t(1u << (id - 1));
        advance();
    }

    // 黙った子を飛ばすときは true を返し、out を送る（送り終えたら sent()）
    bool poll(uint32_t now, Packet& out) {
        if (!active_ || int32_t(now - last_us_) < int32_t(GAP_US)) return false;
        const uint8_t dead = uint8_t(expect_);
        pos_ = 0;
        advance();
        if (!active_) return false;
        out = make_packet(dead, CMD_CHAIN);
        return true;
    }

    bool active() const { return active_; }
    const BusReading& reading() const { return reading_; }

private:
    void advance() {
        if (++expect_ > NUM_JOINTS) active_ = false;
    }

    BusReading reading_;
    int expect_ = 1;
    int pos_ = 0;
    uint8_t buf_[4]{};
    bool active_ = false;
    uint32_t last_us_ = 0;
};

}  // namespace ker
