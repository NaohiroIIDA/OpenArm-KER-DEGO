// Copyright 2026 OpenArm-KER-DEGO contributors
// SPDX-License-Identifier: Apache-2.0
//
// ピンと版。ピンの割り当ては hardware/schematic.md と同じ。
#pragma once

#define KER_FW_VERSION "dego-0.1.0"
#define KER_UPDATED "2026-12-23"
#if KER_PROTO
#define KER_HW_VERSION "dego-proto"
#else
#define KER_HW_VERSION "dego-v1"
#endif
#define KER_PRODUCT "OpenArm KER DEGO controller"

// 既定は pid.codes の試験用の番号。正式な PID を取ったら替える
#ifndef KER_USB_VID
#define KER_USB_VID 0x1209
#endif
#ifndef KER_USB_PID
#define KER_USB_PID 0x0001
#endif

#define PIN_RS485_TX 0   // D6
#define PIN_RS485_RX 1   // D7
#define PIN_RS485_DE 2   // D8（DE と /RE）
#define PIN_LED_ERR 3    // D10
#define PIN_LED_LINK 4   // D9
#define PIN_ENC_FLT 5    // D3（Low で過電流）
#define PIN_ENC_EN 6     // D4
#define PIN_BUTTON 7     // D5（押すと Low）
#define PIN_ONBOARD_LED 25  // XIAO の黄色の LED（Low で点灯）
#define PIN_USB_MON 26   // D0
#define PIN_ENC_MON 27   // D1

#define RS485_BAUD 2000000
#define CYCLE_US 2000          // 500 Hz（今の KER と同じ）
#define LOW_5V_MV 4500
#define ENC_OFF_MS 500         // 電源の入れ直しで切っておく時間
#define ENC_GRACE_MS 500       // 入れたあと、返事がなくても異常にしない時間
#define WATCHDOG_MS 1000

// 零点の保存場所。XIAO RP2350 のフラッシュは 2 MB（SDK 2.2.0 のボードの定義は 4 MB と書いてあるが、
// 回路図は P25Q16H＝16 Mbit）。最後の 4 KB は、RP2350-E10 の対策で UF2 の書き込みに使われうるので避ける
#define ZERO_FLASH_OFFSET (2 * 1024 * 1024 - 2 * 4096)
