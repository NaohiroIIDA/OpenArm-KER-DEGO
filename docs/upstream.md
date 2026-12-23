# 上流（Enactic の OpenArm KER）の構成

2026-12-23 に上流のリポジトリを読んでまとめたもの。正式な情報は [Enactic の資料](https://docs.openarm.dev/hardware/openarm-ker/general)を見る。

## どこに何があるか

| もの | 置き場所 | ライセンス |
| --- | --- | --- |
| 機構（全体の STEP）、BOM、治具、基板、ケーブル | [openarm_hardware](https://github.com/enactic/openarm_hardware) の v2 の Google Drive の「OpenArm KER」（Releases に写しがある。正しいのは Google Drive） | CERN-OHL-S 2.0 |
| ファームウェア（M5 と、エンコーダ） | [openarm_ker_firmware](https://github.com/enactic/openarm_ker_firmware) | Apache 2.0 |
| PC 側のライブラリと道具（`KERStream`、`openarm-ker-cli`） | [openarm_ker](https://github.com/enactic/openarm_ker) | Apache 2.0 |
| dora のノード | [dora-openarm-ker](https://github.com/enactic/dora-openarm-ker) | Apache 2.0 |
| 組み立ての資料 | [docs.openarm.dev](https://docs.openarm.dev/hardware/openarm-ker/general) | |

## 仕組み

```
関節ごとのエンコーダ基板 ×16 ──RS-485（2 Mbps、数珠つなぎ）── M5Stack CoreS3 ──USB── PC
（ATtiny1616 ＋ 磁気センサ TLE5012B）                        （ESP32-S3、画面はタッチ式）
```

- **エンコーダ基板**：関節ごとに1枚。ATtiny1616 が TLE5012B（15 ビットの角度）を読み、RS-485 で送る。ID（0〜31）はファームウェアを書くときに決める。書き込みは UPDI（Adafruit UPDI Friend など）
- **数珠つなぎ**：エンコーダは、前の基板が送ったのを聞いてから自分が送る。途中の1枚が黙ると、その先がすべて届かなくなる
- **M5Stack CoreS3**：エンコーダの値を集め、零点（治具で合わせた値。M5 の中に保存）を引き、USB で PC へ送る。PlatformIO（espressif32 7.1.0、board m5stack-cores3）
- 16 チャンネル：右腕の J1〜J7・グリッパ、左腕の J1〜J7・グリッパ

## 電気の構成

[openarm_hardware 2.0.0](https://github.com/enactic/openarm_hardware/releases/tag/2.0.0) の「OpenArm KER/Elec」の回路図とケーブルの資料で確かめた。

- **M5 用の基板**（RS485 Bus Board V2-1）：M5 の M-BUS に重ねる。RS-485 のトランシーバ SP485EEN（5 V で動く）、コネクタ2つ、終端 120 Ω、100 nF だけ。DE と /RE はつないである。ヒューズ、静電気の保護、バイアス抵抗はない
- **エンコーダ基板**：5 V で動く。トランシーバは HGX485EIDQ。コネクタ2つ（入と出は並列）。5 V に TVS（SMF6.0A）。終端抵抗はない
- **コネクタ**：JST SH 4 ピン（基板 SM04B-SRSS-TB、ケーブル SHR-04V-S-B）。1: +5V（赤）、2: A（白）、3: B（緑）、4: GND（黒）
- **つなぎ方**：まとめ役のコネクタ2つから、右腕と左腕に分かれる。電気の上では1本のバス
- **ケーブル**：AWG28 × 4 芯、両端とも同じ番号どうしをつなぐ。片腕で、まとめ役から順に 120、90、175、90、175、80、80、120 mm

## USB の通信（変えないもの）

- USB の ID：303a:4002（Espressif の VID）、ベンダークラス、エンドポイント 0x01（出）・0x81（入）、64 バイト
- 命令（PC → KER）：0x00 PING（状態は変えない）、0x01 STANDBY、0x02 STREAM、0x03 ZERO_ALL（全関節の零点を今の値にする）、0x04 と2バイトのマスク（選んだ関節だけ零点を合わせる）。0x05 DIAG は PC 側のライブラリにはあるが、ファームウェア 2.1.0 にはまだない
- PING の返事：先頭 0xA5 0x50。ファームウェアの版、ハードの版、更新日、送るデータの項目の一覧（名前・型・数）
- データ（KER → PC）：先頭 0xA5 0x5A、項目の一覧どおりの値、チェックサム1バイト。項目は timestamp（uint32、マイクロ秒）、angles（float ×16、度）、error_mask（uint16）、seq（uint32）
- 送る速さ：約 500 Hz

## KER の状態と画面

| 状態 | 画面 | 入り方 |
| --- | --- | --- |
| STANDBY | 関節ごとの棒グラフ。下の端に零点合わせ（確かめの画面が出る）と START、右上に JUMP STOP の入り切り「JD: ON/OFF」 | 起動したとき、PC から STANDBY、画面の STOP、JUMP STOP |
| STREAM | 黒い画面に赤い STOP のボタンだけ（x 90〜230、y 200〜240。画面は 320×240） | PC から STREAM、画面の START |

- タッチは指を離したときに反応する。STREAM の間は、STOP のボタンの範囲だけを見る。STANDBY の間は、下の端の START に触れるとストリームが再開する
- JUMP STOP：角度が最後の正しい値から 30° 以上（`JUMP_THRESHOLD_DEG`）ずれた状態が 20 フレーム（`JUMP_CONFIRM_FRAMES`）続くと STANDBY に入る。それより短ければ、前の値に置き換えて送り続ける。STREAM を始めると印は消える
- 版：ファームウェア 2.1.0、ハード 2.0.0（2026-11 の時点）
