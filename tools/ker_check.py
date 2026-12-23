#!/usr/bin/env python3
"""まとめ役の状態を見る・零点を合わせる道具。

  python ker_check.py          角度、エラー、5 V の電圧、受信の速さを 0.5 秒ごとに表示する（Ctrl-C で終わる）
  python ker_check.py --zero   治具で合わせた今の姿勢を、全関節の零点にする（確かめてから書く）

DEGO やほかのソフトを止めてから使う。準備: pip install openarm_ker pyusb、libusb。
"""

import argparse
import sys
import time

from openarm_ker.ker_stream import CMD_STREAM, CMD_ZERO_ALL, KERStream

NAMES = [f"{s}{n}" for s in "RL" for n in ("1", "2", "3", "4", "5", "6", "7", "G")]
RESET = ["電源投入", "ブラウンアウト", "ウォッチドッグ", "リセット端子", "その他"]


def joints(mask):
    return " ".join(n for i, n in enumerate(NAMES) if mask >> i & 1) or "なし"


def notes(status):
    """status の中身（firmware/src/core/protocol.h）を言葉にする"""
    out = []
    if status & 1:
        out.append(f"JUMP STOP（{NAMES[status >> 4 & 15]}）")
    for bit, text in ((1, "エンコーダの過電流"), (2, "USB の 5 V が低い"), (3, "エンコーダの 5 V が低い"), (11, "零点が未保存")):
        if status >> bit & 1:
            out.append(text)
    return "、".join(out) or "異常なし"


def show(ker):
    last_seq = None
    while True:
        time.sleep(0.5)
        d, s = ker.latest(), ker.stats()
        if d is None or d["seq"] == last_seq:
            why = notes(d["status"]) if d and "status" in d else ""
            print(f"データが来ていません（USB：{'接続' if s['link_up'] else '切断'}）{why}")
            continue
        last_seq = d["seq"]
        print("  ".join(f"{n}:{a:7.1f}" for n, a in zip(NAMES[:8], d["angles"][:8])))
        print("  ".join(f"{n}:{a:7.1f}" for n, a in zip(NAMES[8:], d["angles"][8:])))
        line = f"{s['rate_hz']:.0f} Hz  取りこぼし {s['lost']}  返事なし・復帰中: {joints(d['error_mask'])}"
        if "status" in d:
            line += f"\n{notes(d['status'])}  リセット: {RESET[min(d['status'] >> 8 & 7, 4)]}"
            if d["usb_mv"]:  # 試作（proto）では測れないので 0
                line += f"  USB {d['usb_mv'] / 1000:.2f} V  エンコーダ {d['enc_mv'] / 1000:.2f} V"
        print(line + "\n")


def zero(ker):
    ker.send_command(CMD_STREAM)
    time.sleep(0.5)
    d = ker.latest()
    if d is None:
        sys.exit("データが来ないので、零点は変えていません")
    if d["error_mask"]:
        sys.exit(f"返事のない関節があるので、零点は変えていません: {joints(d['error_mask'])}")
    if input("治具に固定しましたか？ 全関節の零点を今の姿勢に書き換えます [yes/N]: ") != "yes":
        sys.exit("やめました")
    ker.send_command(CMD_ZERO_ALL)
    time.sleep(0.5)
    ker.send_command(CMD_STREAM)
    time.sleep(0.5)
    d = ker.latest()
    print("書いたあとの角度:", " ".join(f"{n}:{a:.1f}" for n, a in zip(NAMES, d["angles"])))
    if d.get("status", 0) >> 11 & 1:
        sys.exit("零点を保存できませんでした")


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--vid", type=lambda x: int(x, 0), default=0x1209)
    p.add_argument("--pid", type=lambda x: int(x, 0), default=0x0001)
    p.add_argument("--zero", action="store_true", help="全関節の零点を合わせる")
    a = p.parse_args()
    with KERStream(vid=a.vid, pid=a.pid) as ker:
        print(ker.metadata)
        if a.zero:
            zero(ker)
            return
        ker.send_command(CMD_STREAM)
        try:
            show(ker)
        except KeyboardInterrupt:
            pass


if __name__ == "__main__":
    main()
