# hardware

上流（[openarm_hardware](https://github.com/enactic/openarm_hardware) の OpenArm KER）から変えた機構・基板・ケーブルを置く。ライセンスは CERN-OHL-S 2.0（[LICENSE-HARDWARE](../LICENSE-HARDWARE)）。

上流のままの物は置かない。使った版と出典をここに書く。

## まとめ役の基板

| もの | 中身 |
| --- | --- |
| [ker_controller_schematic.pdf](ker_controller_schematic.pdf) | 回路図（PDF） |
| [schematic.md](schematic.md) | 部品と接続の一覧 |
| [easyeda/OpenArm-KER-DEGO/](easyeda/OpenArm-KER-DEGO/) | EasyEDA Pro のプロジェクトの写し（`.eprj3`）。回路図と基板（PCB） |
| [pcb.md](pcb.md) | 基板の配置と配線（たたき台）、決まっていないこと |
| [ker_controller_pcb.png](ker_controller_pcb.png) | 基板の画像 |

回路図を直したら、PDF・一覧・プロジェクトの写しをそろえて更新する。基板を直したら、`pcb.md`・画像・プロジェクトの写しをそろえて更新する。
