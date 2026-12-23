# OpenArm-KER-DEGO

**OpenArm KER を自作するプロジェクト（非公式）**

> An unofficial project to build more units of [OpenArm KER](https://github.com/enactic/openarm_ker) (the leader arm for OpenArm) from Enactic's open designs, and to make it more robust for mobile-manipulator demos such as OpenArm-DEGO. It keeps the joint encoders and the RS-485 chain, replaces the M5Stack CoreS3 with a custom board built around a Seeed Studio XIAO RP2350, without a touch screen, and keeps the KER USB protocol so the existing software keeps working. Not affiliated with or endorsed by Enactic, Inc.

OpenArm KER（Kinematic Equivalent Replica）は、OpenArm の両腕を遠隔操作するためのリーダー（操作する人が体に着けて動かす腕の模型）です。Enactic, Inc. が設計を公開しています。

このプロジェクトでは、その公開設計を土台にして KER を自作し、台数を増やします。あわせて、移動ロボット OpenArm-DEGO のデモで分かった不安定な所を直します。

**Enactic の公式のプロジェクトではありません**。KER の正式な情報は、[Enactic の資料](https://docs.openarm.dev/hardware/openarm-ker/general)を見てください。

## なぜ作るか

- **数が少ない**：KER が足りず、デモや練習を同時に行えない
- **安定しない**：デモ中に KER が何度も止まり、腕が付いてこなくなった（[背景](docs/background.md)）
  - 画面の STOP（タッチ式）に、カバーの上から体が触れると止まる
  - 関節の角度が飛んだと判断すると、自分で止まる（JUMP STOP）
  - USB が切れて、中のマイコンが再起動することがある（原因はまだ分からない）
  - USB ケーブルとの相性があり、使えるケーブルが限られる

## 方針

1. **公開設計を土台にする**：Enactic が公開している機構（STEP・BOM・治具）、関節ごとのエンコーダ基板とその数珠つなぎ（RS-485）、ケーブルを使う。一から設計し直さない
2. **まとめ役を RP2350 の基板に替える**：上流の M5Stack CoreS3（タッチ画面つき）をやめ、[XIAO RP2350](https://wiki.seeedstudio.com/xiao_rp2350_arduino/) を載せた自作の基板にする。画面はなくし、LED で状態を見せる。零点合わせと状態の表示は PC の道具で行う（[まとめ役の基板の設計の考え](docs/controller.md)）
3. **通信の中身は KER と同じにする**：命令と送るデータの形を変えない。USB の ID だけは、Espressif の VID を使えないので新しくする。PC 側のソフト（[openarm_ker](https://github.com/enactic/openarm_ker)、[dora-openarm-ker](https://github.com/enactic/dora-openarm-ker)、DEGO のソフト）は、新しい ID を指定する小さな変更だけで使える
4. **不安定な所を、分かった順に直す**：直した内容と理由は記録し、上流（Enactic）にも伝えられる形にする
5. **作り方を残す**：2台目からは、この資料を見れば誰でも作れるようにする

## 進め方

| 段階 | すること |
| --- | --- |
| 1. 資料を集める | 上流の STEP・BOM・基板・ケーブル・ファームウェアを集め、部品代と作る手間を出す（[上流の構成](docs/upstream.md)） |
| 2. まとめ役を試作する | XIAO RP2350 と RS-485 のモジュールを今の KER の数珠つなぎにつなぎ、16 チャンネルを読んで、今の KER と同じデータを PC へ送る |
| 3. 1台目を作る | まとめ役の基板を作り、上流の機構とエンコーダと合わせる。DEGO で遠隔操作できるかを確かめる |
| 4. 安定させる | JUMP STOP、USB の切断・再起動、ケーブルの相性を、一つずつ直す（[課題](https://github.com/NaohiroIIDA/OpenArm-KER-DEGO/issues)） |
| 5. 台数を増やす | 作り方の手順と治具をまとめ、2台目以降を作る |

作業は GitHub の Issue で管理します。

## フォルダ

| フォルダ | 中身 |
| --- | --- |
| [docs/](docs/) | 背景、上流の構成、作り方、試験の記録 |
| [hardware/](hardware/) | まとめ役の基板と、機構・ケーブルのうち上流から変えたもの（上流のままの物は置かず、出典を書く） |
| [firmware/](firmware/) | まとめ役（XIAO RP2350）のファームウェア |
| [tools/](tools/) | 試験や調整に使う PC 側の道具 |

## ライセンス

- ハードウェア（[hardware/](hardware/) の設計データ）：[CERN Open Hardware Licence Version 2 - Strongly Reciprocal](LICENSE-HARDWARE)。上流の [openarm_hardware](https://github.com/enactic/openarm_hardware) と同じ
- ソフトウェアとファームウェア（それ以外）：[Apache License 2.0](LICENSE)。上流の [openarm_ker_firmware](https://github.com/enactic/openarm_ker_firmware)、[openarm_ker](https://github.com/enactic/openarm_ker) と同じ

上流の設計とソフトの著作権は Enactic, Inc. にあります。詳しくは [NOTICE](NOTICE) を見てください。
