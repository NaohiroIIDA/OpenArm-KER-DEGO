// Copyright 2026 OpenArm-KER-DEGO contributors
// SPDX-License-Identifier: Apache-2.0
//
// まとめ役（XIAO RP2350）。
//   コア1：RS-485 の数珠つなぎを 500 Hz で読む
//   コア0：角度の計算、USB、LED、ボタン、電源の見張り、零点の保存
#include <cmath>
#include <cstring>
#include <initializer_list>

#include "config.h"
#include "core/chain.h"
#include "core/joints.h"
#include "core/panel.h"
#include "core/protocol.h"
#include "hardware/adc.h"
#include "hardware/flash.h"
#include "hardware/gpio.h"
#include "hardware/structs/powman.h"
#include "hardware/uart.h"
#include "hardware/watchdog.h"
#include "pico/flash.h"
#include "pico/multicore.h"
#include "pico/stdlib.h"
#include "pico/util/queue.h"
#include "tusb.h"

using namespace ker;

namespace {

queue_t readings;
volatile uint32_t bus_beat = 0;  // コア1が回っている印

// ---- コア1：RS-485 ----

void rs485_send(const Packet& p) {
    gpio_put(PIN_RS485_DE, 1);
    busy_wait_us_32(2);
    uart_write_blocking(uart0, p.bytes, sizeof p.bytes);
    uart_tx_wait_blocking(uart0);  // 最後のビットが出るまで待ってから受信に戻す
    gpio_put(PIN_RS485_DE, 0);
}

void bus_main() {
    flash_safe_execute_core_init();  // 零点を書く間、このコアを止められるようにする
    ChainReader chain;
    uint32_t next = time_us_32();
    while (true) {
        while (int32_t(time_us_32() - next) < 0) tight_loop_contents();
        while (uart_is_readable(uart0)) uart_getc(uart0);  // 前の回の残りを捨てる
        const uint32_t t0 = time_us_32();
        next += CYCLE_US;
        // 遅れたら（黙っている子が多い、零点を書いた）、まとめて取り返そうとしない
        if (int32_t(t0 - next) >= 0) next = t0 + CYCLE_US;

        rs485_send(chain.start(t0));
        chain.sent(time_us_32());
        while (chain.active()) {
            while (uart_is_readable(uart0)) chain.on_byte(uint8_t(uart_getc(uart0)), time_us_32());
            Packet p;
            if (chain.poll(time_us_32(), p)) {
                rs485_send(p);
                chain.sent(time_us_32());
            }
        }
        BusReading r = chain.reading();
        queue_try_add(&readings, &r);
        bus_beat = bus_beat + 1;
    }
}

// ---- 零点の保存 ----

struct ZeroStore {
    uint32_t magic, version;
    float zero[NUM_JOINTS];
    uint32_t check;
};
constexpr uint32_t ZERO_MAGIC = 0x5A52454B;  // "KERZ"

uint32_t fnv(const ZeroStore& z) {
    uint32_t h = 2166136261u;
    const uint8_t* p = reinterpret_cast<const uint8_t*>(&z);
    for (size_t i = 0; i < offsetof(ZeroStore, check); i++) h = (h ^ p[i]) * 16777619u;
    return h;
}

bool load_zeros(float* out) {
    ZeroStore z;
    memcpy(&z, reinterpret_cast<const void*>(XIP_BASE + ZERO_FLASH_OFFSET), sizeof z);
    if (z.magic != ZERO_MAGIC || z.version != 1 || z.check != fnv(z)) return false;
    for (float v : z.zero)
        if (!std::isfinite(v)) return false;
    memcpy(out, z.zero, sizeof z.zero);
    return true;
}

bool save_zeros(const float* zeros) {
    static uint8_t page[FLASH_PAGE_SIZE];
    ZeroStore z{ZERO_MAGIC, 1, {}, 0};
    memcpy(z.zero, zeros, sizeof z.zero);
    z.check = fnv(z);
    memset(page, 0xFF, sizeof page);
    static_assert(sizeof z <= sizeof page);
    memcpy(page, &z, sizeof z);
    const auto write = [](void*) {
        flash_range_erase(ZERO_FLASH_OFFSET, FLASH_SECTOR_SIZE);
        flash_range_program(ZERO_FLASH_OFFSET, page, FLASH_PAGE_SIZE);
    };
    float check[NUM_JOINTS];
    return flash_safe_execute(write, nullptr, 500) == PICO_OK && load_zeros(check) &&
           memcmp(check, zeros, sizeof check) == 0;
}

// ---- リセットの理由 ----

ResetReason reset_reason() {
    if (watchdog_enable_caused_reboot()) return ResetReason::Watchdog;  // UF2 の書き込みのあとは含まない
    const uint32_t r = powman_hw->chip_reset;
    if (r & POWMAN_CHIP_RESET_HAD_POR_BITS) return ResetReason::PowerOn;
    if (r & POWMAN_CHIP_RESET_HAD_BOR_BITS) return ResetReason::Brownout;
    if (r & POWMAN_CHIP_RESET_HAD_RUN_LOW_BITS) return ResetReason::ResetPin;
    return ResetReason::Other;
}

// ---- 電源の見張り ----

struct Supply {
    uint16_t mv = 0;
    bool low = false;
    uint32_t ok_ms = 0;
    void sample(uint input, bool expect_on, uint32_t ms) {
        adc_select_input(input);
        mv = uint16_t(uint32_t(adc_read()) * 6600 / 4095);  // 1/2 に分圧してある
        if (!expect_on || mv >= LOW_5V_MV) ok_ms = ms;
        low = ms - ok_ms >= 5;  // 一瞬の読み違いで騒がない
    }
};

Joints joints;
bool ping_pending = false;
uint16_t zero_pending = 0;

void on_command(uint8_t cmd, uint16_t mask) {
    switch (cmd) {
        case CMD_PING: ping_pending = true; break;
        case CMD_STANDBY: joints.stop(); break;
        case CMD_STREAM: joints.start(); break;
        case CMD_ZERO_ALL: zero_pending = ALL_JOINTS; break;
        case CMD_ZERO_MASK: zero_pending |= mask; break;
    }
}

void init_pins() {
    gpio_init(PIN_RS485_DE);
    gpio_put(PIN_RS485_DE, 0);
    gpio_set_dir(PIN_RS485_DE, GPIO_OUT);
    uart_init(uart0, RS485_BAUD);
    gpio_set_function(PIN_RS485_TX, GPIO_FUNC_UART);
    gpio_set_function(PIN_RS485_RX, GPIO_FUNC_UART);
    gpio_pull_up(PIN_RS485_RX);  // 送っている間、受信の線が浮かないように

    for (uint pin : {PIN_LED_LINK, PIN_LED_ERR, PIN_ONBOARD_LED}) {
        gpio_init(pin);
        gpio_set_dir(pin, GPIO_OUT);
    }
    gpio_init(PIN_BUTTON);
    gpio_pull_up(PIN_BUTTON);
#if !KER_PROTO
    gpio_init(PIN_ENC_FLT);
    gpio_pull_up(PIN_ENC_FLT);
    gpio_init(PIN_ENC_EN);
    gpio_put(PIN_ENC_EN, 0);
    gpio_set_dir(PIN_ENC_EN, GPIO_OUT);
    adc_init();
    adc_gpio_init(PIN_USB_MON);
    adc_gpio_init(PIN_ENC_MON);
#endif
}

void set_lamps(Lamps l) {
    gpio_put(PIN_LED_LINK, l.link);
    gpio_put(PIN_LED_ERR, l.err);
    gpio_put(PIN_ONBOARD_LED, !l.link);
}

}  // namespace

int main() {
    const ResetReason reason = reset_reason();
    bool show_bad_reset = reason == ResetReason::Brownout || reason == ResetReason::Watchdog;

    init_pins();
    set_lamps({true, true});  // 0.5 秒つけて、球切れを確かめる

    float zeros[NUM_JOINTS]{};
    bool have_zeros = load_zeros(zeros);
    joints.set_zeros(zeros);

    tusb_init();
    queue_init(&readings, sizeof(BusReading), 4);
    multicore_launch_core1(bus_main);
    watchdog_enable(WATCHDOG_MS, true);

    CommandParser commands(on_command);
    Button button;
    JointBlinker blinker;
    Supply usb5, enc5;
    bool enc_on = false, overcurrent = false;
    uint32_t enc_change_ms = 0;       // これを過ぎたらエンコーダの電源を入れる
    [[maybe_unused]] uint32_t enc_since_ms = 0;
    uint32_t seq = 0, last_beat = 0, beat_ms = 0, sent_ms = 0;
    Mode last_mode = Mode::Standby;

    const auto status = [&] {
        uint16_t s = uint16_t(uint16_t(reason) << ST_RESET_SHIFT);
        if (joints.jump_joint() >= 0) s |= uint16_t(ST_JUMP | joints.jump_joint() << ST_JUMP_JOINT_SHIFT);
        if (overcurrent) s |= ST_ENC_OVERCURRENT;
        if (usb5.low) s |= ST_USB_LOW;
        if (enc5.low) s |= ST_ENC_LOW;
        if (!have_zeros) s |= ST_NO_ZERO;
        return s;
    };

    while (true) {
        tud_task();
        const uint32_t ms = to_ms_since_boot(get_absolute_time());

        // コア1が止まったら、ウォッチドッグに再起動させる
        if (bus_beat != last_beat) {
            last_beat = bus_beat;
            beat_ms = ms;
        }
        if (ms - beat_ms < 300) watchdog_update();

        // エンコーダの電源
        if (!enc_on && int32_t(ms - enc_change_ms) >= 0) {
            enc_on = true;
            enc_since_ms = ms;
#if !KER_PROTO
            gpio_put(PIN_ENC_EN, 1);
#endif
            joints.grace_until(time_us_32() + ENC_GRACE_MS * 1000);
        }
#if !KER_PROTO
        static uint32_t adc_ms = 0;
        if (ms != adc_ms) {
            adc_ms = ms;
            usb5.sample(0, true, ms);
            enc5.sample(1, enc_on && ms - enc_since_ms > 100, ms);
        }
        overcurrent = enc_on && !gpio_get(PIN_ENC_FLT);
#endif

        // PC からの命令
        if (tud_vendor_available()) {
            uint8_t buf[64];
            commands.feed(buf, tud_vendor_read(buf, sizeof buf));
        }
        if (joints.mode() != last_mode) {
            last_mode = joints.mode();
            if (last_mode == Mode::Stream) {
                show_bad_reset = false;
                sent_ms = ms;
                blinker.cancel();
            }
        }
        if (zero_pending) {
            if (joints.zero(zero_pending)) {
                watchdog_update();
                have_zeros = save_zeros(joints.zeros());
            }
            zero_pending = 0;
        }
        if (ping_pending && tud_vendor_write_available() >= sizeof(PingReply)) {
            ping_pending = false;
            PingReply r = make_ping_reply(KER_FW_VERSION, KER_HW_VERSION, KER_UPDATED);
            for (int i = 0; i < NUM_JOINTS; i++) {
                r.joints[i].angle = joints.angle(i);
                r.joints[i].ok = !(joints.error_mask() >> i & 1);
            }
            tud_vendor_write(&r, sizeof r);
            tud_vendor_write_flush();
        }

        // 1回分の読み取り
        BusReading r;
        if (queue_try_remove(&readings, &r)) {
            joints.update(r);
            // JUMP STOP に入ったときは、理由を書いた1枚を最後に送ってからやめる
            if (joints.take_just_jumped() || joints.mode() == Mode::Stream) {
                Frame f;
                f.timestamp = r.start_us;
                for (int i = 0; i < NUM_JOINTS; i++) f.angles[i] = joints.angle(i);
                f.error_mask = joints.error_mask();
                f.seq = seq++;
                f.status = status();
                f.usb_mv = usb5.mv;
                f.enc_mv = enc5.mv;
                seal(f);
                // PC が読んでいなければ、古いものをためずに1枚まるごと捨てる（seq が飛ぶ）
                if (tud_vendor_mounted() &&
                    tud_vendor_write_available() >= CFG_TUD_VENDOR_TX_BUFSIZE - 2 * sizeof f) {
                    tud_vendor_write(&f, sizeof f);
                    tud_vendor_write_flush();
                    sent_ms = ms;
                }
            }
        }

        // ボタン
        const bool standby = joints.mode() == Mode::Standby;
        switch (button.update(!gpio_get(PIN_BUTTON), standby, ms)) {
            case ButtonEvent::Short: {
                uint16_t mask = joints.silent_mask();
                if (joints.jump_joint() >= 0) mask |= uint16_t(1u << joints.jump_joint());
                blinker.start(mask, ms);
                joints.clear_jump();
                show_bad_reset = false;
                break;
            }
            case ButtonEvent::Long:
#if !KER_PROTO
                gpio_put(PIN_ENC_EN, 0);
                enc_on = false;
                enc_change_ms = ms + ENC_OFF_MS;
                joints.grace_until(time_us_32() + (ENC_OFF_MS + ENC_GRACE_MS) * 1000);
#endif
                break;
            case ButtonEvent::None: break;
        }

        // LED
        if (ms < 500 || button.long_ready(ms)) {
            set_lamps({true, true});
        } else {
            Lamps l = lamps({tud_mounted() && !tud_suspended(), !standby, ms - sent_ms < 500,
                             overcurrent || usb5.low || enc5.low, joints.jump_joint() >= 0,
                             joints.silent_mask() != 0, show_bad_reset},
                            ms);
            if (blinker.active()) l.err = blinker.tick(ms);
            set_lamps(l);
        }
    }
}
