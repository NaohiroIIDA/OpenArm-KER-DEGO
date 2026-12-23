// Copyright 2026 OpenArm-KER-DEGO contributors
// SPDX-License-Identifier: Apache-2.0
//
// ハードに触らない部分の試験（PC で動かす）。引数にファイル名を渡すと、PING の返事とデータの
// 見本を書き出す（test_protocol.py が、上流の PC 側のライブラリで読めるかを確かめる）。
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <string>
#include <vector>

#include "core/chain.h"
#include "core/joints.h"
#include "core/panel.h"
#include "core/protocol.h"

using namespace ker;

static int failures = 0;
#define CHECK(c) \
    do { \
        if (!(c)) { std::printf("NG %s:%d  %s\n", __func__, __LINE__, #c); failures++; } \
    } while (0)
#define NEAR(a, b, e) CHECK(std::fabs((a) - (b)) <= (e))

// ---- 数珠つなぎ：エンコーダ 16 枚をまねる（encoder/src/main.cpp と同じ決まり） ----

struct Bus {
    bool dead[17]{};
    uint32_t raw[17]{};
    uint32_t reply_us = 30;  // 聞いてから答えるまで
    struct Ev { uint32_t t; uint8_t b; };
    std::deque<Ev> wire;
    uint32_t busy_until = 0;
    int collisions = 0, master_sends = 0;

    // パケットが線に流れ終わる時刻 end に、次の番号が聞き取って答える
    void heard(const Packet& p, uint32_t end) {
        const int next = ((p.bytes[0] & 0x7C) >> 2) + 1;
        if ((p.bytes[0] & 3) != 2 || next > 16 || dead[next]) return;
        const Packet q = make_packet(uint8_t(next), 2, raw[next]);
        const uint32_t s = end + reply_us;
        for (int i = 0; i < 4; i++) wire.push_back({s + 5u * (i + 1), q.bytes[i]});
        busy_until = s + 20;
        heard(q, s + 20);
    }
    uint32_t master(const Packet& p, uint32_t now) {
        master_sends++;
        if (int32_t(now - busy_until) < 0) collisions++;
        busy_until = now + 22;
        heard(p, now + 22);
        return now + 22;
    }
    uint32_t cycle(ChainReader& c, uint32_t t) {
        wire.clear();
        busy_until = t;
        t = master(c.start(t), t);
        c.sent(t);
        while (c.active()) {
            while (!wire.empty() && int32_t(t - wire.front().t) >= 0) {
                c.on_byte(wire.front().b, t);
                wire.pop_front();
            }
            Packet p;
            if (c.poll(t, p)) {
                t = master(p, t);
                c.sent(t);
            }
            t++;
        }
        return t;
    }
};

static void test_chain() {
    Bus bus;
    for (int i = 1; i <= 16; i++) bus.raw[i] = uint32_t(i * 100003) & 0x1FFFFF;
    const auto values_ok = [&](const BusReading& r) {
        for (int i = 1; i <= 16; i++)
            if (!bus.dead[i] && r.raw[i - 1] != bus.raw[i]) return false;
        return true;
    };
    ChainReader c;
    uint32_t t = bus.cycle(c, 1000);
    CHECK(c.reading().responded == 0xFFFF);
    CHECK(values_ok(c.reading()));
    CHECK(bus.master_sends == 1);
    CHECK(t - 1000 < 1000);

    // どの組み合わせで黙っても、生きている子は全部読める。返事と重ならない
    for (uint32_t m = 0; m < 0x10000; m += 37) {
        uint16_t want = 0;
        for (int i = 1; i <= 16; i++) {
            bus.dead[i] = m >> (i - 1) & 1;
            if (!bus.dead[i]) want |= uint16_t(1u << (i - 1));
        }
        bus.cycle(c, 0xFFFFFF00u);  // 時計が一回りするところ
        if (c.reading().responded != want || !values_ok(c.reading())) {
            CHECK(!"dead mask");
            break;
        }
    }
    CHECK(bus.collisions == 0);

    // 化けた番号や途中で切れたパケットは受け取らない
    c.start(0);
    for (uint8_t b : {uint8_t(0x80 | 5 << 2 | 2), uint8_t(1), uint8_t(2), uint8_t(3)}) c.on_byte(b, 1);
    CHECK(c.reading().responded == 0);
    const Packet p = make_packet(1, 2, 0x12345);
    c.on_byte(p.bytes[0], 2);
    c.on_byte(p.bytes[1], 2);
    for (uint8_t b : p.bytes) c.on_byte(b, 3);
    CHECK(c.reading().responded == 1 && c.reading().raw[0] == 0x12345);
}

// ---- 角度 ----

static uint32_t raw_of(double deg) {
    deg = std::fmod(std::fmod(deg, 360.0) + 360.0, 360.0);
    return uint32_t(deg / 360.0 * (1 << 21)) & 0x1FFFFF;
}

struct Rig {
    Joints j;
    BusReading r;
    double joint[16]{};  // 関節の角度（零点からの動き。invert の前）
    uint16_t dead = 0;
    uint32_t t = 0xFFFF0000u;  // 途中で時計が一回りする
    Rig() {
        const float z[16]{};
        j.set_zeros(z);
        run(5);
    }
    void step() {
        t += 2000;
        r.start_us = t;
        r.responded = uint16_t(~dead);
        for (int i = 0; i < 16; i++) r.raw[i] = raw_of(JOINTS[i].invert ? -joint[i] : joint[i]);
        j.update(r);
    }
    void run(int n) { while (n--) step(); }
};

static void test_follow() {
    Rig g;
    CHECK(g.j.mode() == Mode::Standby && g.j.error_mask() == 0);
    g.j.start();
    for (int k = 0; k < 200; k++) {  // 可動範囲の中で、0 をまたいで動かす
        g.joint[0] = g.joint[1] = 30.0 * std::sin(k * 0.05);
        g.step();
        NEAR(g.j.angle(0), g.joint[0], 0.01);
        NEAR(g.j.angle(1), g.joint[1], 0.01);
    }
    CHECK(g.j.mode() == Mode::Stream);
    NEAR(g.j.angle(3), 134.95f, 0.01);
}

static void test_zero() {
    Rig g;
    g.joint[2] = 200;  // 組み付けの向きは任意
    g.joint[3] = 77;
    g.run(3);
    g.dead = 1 << 5;
    g.run(60);
    g.j.start();
    CHECK(g.j.zero(ALL_JOINTS) == uint16_t(~(1 << 5)));  // 返事のない関節は変えない
    CHECK(g.j.mode() == Mode::Standby);
    g.run(1);
    NEAR(g.j.angle(2), -90.0f, 0.01);
    NEAR(g.j.angle(3), 134.95f, 0.01);
    // 保存した零点を、起動し直して読んだときも同じ
    Joints k;
    k.set_zeros(g.j.zeros());
    k.update(g.r);
    NEAR(k.angle(2), -90.0f, 0.01);
    NEAR(k.angle(3), 134.95f, 0.01);
}

static void test_jump() {
    Rig g;
    g.j.start();
    g.run(5);
    // 19 回までの化けは、前の値に置き換えて続ける
    g.joint[4] = 50;
    g.run(19);
    CHECK(g.j.mode() == Mode::Stream);
    NEAR(g.j.angle(4), 0.0f, 0.01);
    g.joint[4] = 0;
    g.run(1);
    g.joint[4] = 50;
    g.run(20);
    CHECK(g.j.mode() == Mode::Standby && g.j.jump_joint() == 4);
    CHECK(g.j.take_just_jumped() && !g.j.take_just_jumped());
    g.j.start();
    CHECK(g.j.jump_joint() == -1);
    g.run(50);
    CHECK(g.j.mode() == Mode::Stream);
    NEAR(g.j.angle(4), 50.0f, 0.01);
    // グリッパは JUMP STOP の対象外
    g.joint[7] = -50;
    g.run(30);
    CHECK(g.j.mode() == Mode::Stream);
    NEAR(g.j.angle(7), -50.0f, 0.01);
}

static void test_silent() {
    Rig g;
    g.j.start();
    g.joint[0] = 10;
    g.run(5);
    g.dead = 1;
    g.run(49);
    CHECK(g.j.error_mask() == 0);  // 100 ms までは待つ
    g.run(1);
    CHECK(g.j.error_mask() == 1 && g.j.silent_mask() == 1);
    g.joint[0] = 25;   // 黙っている間に動いた
    g.joint[6] = 20;   // ほかの関節は続く
    g.run(100);
    CHECK(g.j.mode() == Mode::Stream);
    NEAR(g.j.angle(0), 10.0f, 0.01);
    NEAR(g.j.angle(6), 20.0f, 0.01);
    // 戻ったら、毎秒 30° 以下で近づく（15° に 0.5 秒）
    g.dead = 0;
    float prev = g.j.angle(0);
    int n = 0;
    while (g.j.error_mask() && n < 1000) {
        g.step();
        CHECK(std::fabs(g.j.angle(0) - prev) <= 30.0f * 0.002f + 1e-3f);
        prev = g.j.angle(0);
        n++;
    }
    CHECK(n > 245 && n < 256);
    CHECK(g.j.silent_mask() == 0);
    NEAR(g.j.angle(0), 25.0f, 0.1);

    // 差が 30° 以上なら止まる。グリッパも
    for (int joint : {0, 7}) {
        Rig h;
        h.j.start();
        h.run(5);
        h.dead = uint16_t(1 << joint);
        h.run(60);
        h.joint[joint] = -40;
        h.dead = 0;
        h.run(19);
        NEAR(h.j.angle(joint), 0.0f, 0.01);
        h.run(1);
        CHECK(h.j.mode() == Mode::Standby && h.j.jump_joint() == joint);
    }

    // 一度も返事がない関節は 0°・エラーのまま送る。STANDBY で戻れば、すぐ消える
    Joints k;
    BusReading r;
    k.grace_until(500000);
    k.start();
    r.start_us = 1000;
    k.update(r);
    CHECK(k.error_mask() == 0xFFFF && k.silent_mask() == 0 && k.angle(3) == 0.0f);
    r.start_us = 500000;
    k.update(r);
    CHECK(k.silent_mask() == 0xFFFF);
    k.stop();
    r.responded = 0xFFFF;
    k.update(r);
    CHECK(k.error_mask() == 0);
}

// ---- 命令、LED、ボタン ----

static void test_commands() {
    std::vector<std::pair<int, int>> got;
    CommandParser p([&](uint8_t c, uint16_t m) { got.push_back({c, m}); });
    const uint8_t a[] = {1, 0, 4, 0x81, 0x02, 2, 0x55, 3}, b[] = {4, 9}, c[] = {0};
    p.feed(a, sizeof a);
    p.feed(b, sizeof b);
    p.feed(c, sizeof c);
    CHECK((got == std::vector<std::pair<int, int>>{{1, 0}, {0, 0}, {4, 0x8102}, {2, 0}, {3, 0}, {0, 0}}));
}

static int rises(LampInput in, bool Lamps::*lamp, uint32_t ms) {
    int n = 0;
    for (uint32_t t = 1; t <= ms; t++) n += lamps(in, t).*lamp && !(lamps(in, t - 1).*lamp);
    return n;
}

static void test_panel() {
    LampInput in{};
    CHECK(rises(in, &Lamps::link, 3000) == 0 && !lamps(in, 0).link);
    in.usb_mounted = true;
    CHECK(rises(in, &Lamps::link, 3000) == 3);
    in.streaming = in.host_reading = true;
    CHECK(lamps(in, 0).link && lamps(in, 150).link && rises(in, &Lamps::link, 3000) == 0);
    in.host_reading = false;
    CHECK(rises(in, &Lamps::link, 3000) == 15);
    CHECK(!lamps(in, 0).err);
    in.bad_reset = true;
    CHECK(rises(in, &Lamps::err, 15000) == 30);
    in.silent = true;
    CHECK(rises(in, &Lamps::err, 3000) == 15);
    in.jump = true;
    CHECK(lamps(in, 1).err && rises(in, &Lamps::err, 3000) == 0);
    in.power_fault = true;
    CHECK(rises(in, &Lamps::err, 15000) == 20);

    // 右 J3 と左 グリッパ → 長1・短3、長2・短8
    JointBlinker b;
    b.start(1 << 2 | 1 << 15, 1000);
    std::string s;
    uint32_t on = 0;
    for (uint32_t t = 1000; b.active(); t++) {
        if (b.tick(t)) on++;
        else if (on) { s += on > 400 ? 'L' : 's'; on = 0; }
    }
    CHECK(s == "LsssLLssssssss");
    b.start(0, 0);
    CHECK(!b.active());
}

static void test_button() {
    Button b;
    uint32_t t = 0;
    int shorts = 0, longs = 0;
    const auto hold = [&](bool pressed, bool en, uint32_t ms) {
        while (ms--) {
            const ButtonEvent e = b.update(pressed, en, ++t);
            shorts += e == ButtonEvent::Short;
            longs += e == ButtonEvent::Long;
        }
    };
    hold(true, true, 5000);  // 起動したときから押されていた
    hold(false, true, 200);
    CHECK(shorts == 0 && longs == 0);
    hold(true, true, 30);    // 跳ね返り
    hold(false, true, 200);
    CHECK(shorts == 0);
    hold(true, true, 300);
    hold(false, true, 200);
    CHECK(shorts == 1 && longs == 0);
    hold(true, true, 2000);  // 短くも長くもない
    hold(false, true, 200);
    CHECK(shorts == 1 && longs == 0);
    hold(true, true, 3100);
    CHECK(b.long_ready(t));
    hold(false, true, 200);
    CHECK(longs == 1);
    hold(true, false, 300);  // STREAM の間
    hold(false, false, 200);
    hold(true, false, 300);  // STREAM の間に押し、STANDBY になってから離した
    hold(true, true, 3000);
    CHECK(!b.long_ready(t));
    hold(false, true, 200);
    hold(true, true, 300);   // STANDBY で押し、STREAM になってから離した
    hold(true, false, 300);
    hold(false, false, 200);
    CHECK(shorts == 1 && longs == 1);
    hold(false, true, 200);
    hold(true, true, 300);
    hold(false, true, 200);
    CHECK(shorts == 2);
}

static void write_sample(const char* path) {
    FILE* f = std::fopen(path, "wb");
    if (!f) std::exit(2);
    const PingReply p = make_ping_reply("dego-0.1.0", "dego-v1", "2026-12-23");
    std::fwrite(&p, sizeof p, 1, f);
    for (uint32_t n = 0; n < 300; n++) {
        Frame d{};
        d.timestamp = n * 2000;
        for (int i = 0; i < NUM_JOINTS; i++) d.angles[i] = float(n) * 0.5f - float(i) * 10.0f;
        d.error_mask = uint16_t(n);
        d.seq = n;
        d.status = uint16_t(ST_JUMP | 9 << ST_JUMP_JOINT_SHIFT);
        d.usb_mv = 5010;
        d.enc_mv = 4980;
        seal(d);
        std::fwrite(&d, sizeof d, 1, f);
    }
    std::fclose(f);
}

int main(int argc, char** argv) {
    test_chain();
    test_follow();
    test_zero();
    test_jump();
    test_silent();
    test_commands();
    test_panel();
    test_button();
    if (argc > 1) write_sample(argv[1]);
    std::printf(failures ? "%d 件失敗\n" : "すべて成功\n", failures);
    return failures != 0;
}
