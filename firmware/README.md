# firmware

まとめ役（XIAO RP2350）のファームウェア。上流の M5 のファームウェア（[openarm_ker_firmware](https://github.com/enactic/openarm_ker_firmware)）の 2.1.0 をもとにしたもので、ライセンスは Apache 2.0（[LICENSE](../LICENSE)）。エンコーダのファームウェアは上流のまま使うので、ここには置かない。

**実機ではまだ動かしていない**（2026-12-23）。PC での試験と、組み立て（コンパイル）だけ済んでいる。

## 2種類ある

| ファイル | 使う所 |
| --- | --- |
| `ker_controller_proto.uf2` | 上流の RS-485 基板に配線した試作（[配線](../docs/controller.md#試作の仮設の取り付け)）。電源の見張りと入り切りがない |
| `ker_controller_v1.uf2` | [自作の基板](../hardware/schematic.md) |

LED とボタンがない試作でも動く。XIAO の黄色の LED は、通信の LED と同じ光り方をする。

## 組み立てと書き込み

CMake と `arm-none-eabi-gcc` が要る。Pico SDK 2.2.0 は、`PICO_SDK_PATH` がなければ自動で取ってくる。

```bash
cmake -S firmware -B build && cmake --build build -j
```

XIAO の BOOT を押しながら USB につなぎ、現れたドライブに UF2 を写す。

## 試験（PC だけでできる）

```bash
cd firmware
clang++ -std=c++17 -Wall -Wextra -Isrc test/test_core.cpp -o /tmp/test_core && /tmp/test_core /tmp/sample.bin
python test/test_protocol.py /tmp/sample.bin   # pip install openarm_ker
```

2つ目は、上流の PC 側のライブラリでデータを読めることを確かめる。

## つなぐ

USB の ID は、正式な PID を取るまで [pid.codes](https://pid.codes/) の試験用（1209:0001）を使う。配る物には使えない。

```bash
openarm-ker-cli ping --vid 0x1209 --pid 0x0001   # 上流の道具でつながるか
python tools/ker_check.py                        # 角度、エラー、電圧
python tools/ker_check.py --zero                 # 零点合わせ
```

Linux では udev のルールが要る：`SUBSYSTEM=="usb", ATTRS{idVendor}=="1209", ATTRS{idProduct}=="0001", MODE="0666"`

M5 に保存してある零点は引き継げない。まとめ役を替えたら、治具で零点を合わせ直す。

## 上流から変えたこと

| 上流 | ここ |
| --- | --- |
| 1 ms ごとに読み始める | 2 ms ごと。前の読み取りが終わってから始める |
| エンコーダが1枚黙ると、その先もすべて届かない | 0.3 ms 待っても返事がなければ、まとめ役がその番号の代わりに送り、先を続けて読む |
| 黙っても正常のまま（タイムアウトがない） | 100 ms で `error_mask` を立てる。戻ったときは毎秒 30° 以下で近づける（[決まり](../docs/switch-led.md)） |
| JUMP STOP のあと、何も送らない | 理由を書いた1枚を最後に送る |
| 零点の命令は、送っている間もその場で効く | 先に STANDBY に入る。返事のない関節の零点は変えない |
| 1回の受信で命令を1つだけ読む | 続けて届いた命令も読む |
| 項目は 4 つ | `status`・`usb_mv`・`enc_mv` を足した（中身は [protocol.h](src/core/protocol.h)） |

## 中身

| ファイル | 中身 |
| --- | --- |
| [src/core/chain.h](src/core/chain.h) | 数珠つなぎの読み取り |
| [src/core/joints.h](src/core/joints.h) | 角度の計算、返事のない関節、JUMP STOP |
| [src/core/protocol.h](src/core/protocol.h) | PC との通信の形 |
| [src/core/panel.h](src/core/panel.h) | LED とボタン |
| [src/main.cpp](src/main.cpp)、[src/config.h](src/config.h) | ハードに触る部分、ピン、版 |
