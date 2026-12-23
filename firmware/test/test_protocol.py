"""PC との通信の形を、上流の PC 側のライブラリ（openarm_ker の KERStream）で読んで確かめる。

使い方: python test_protocol.py <test_core が書き出した見本のファイル>（pip install openarm_ker が要る）
"""

import sys

from openarm_ker.ker_stream import KERStream

data = open(sys.argv[1], "rb").read()
ker = KERStream()
pending = [data[:253]]
ker.send_command = lambda cmd: None
ker._read_raw = lambda size: pending.pop(0) if pending else b""
ker._ping_and_fetch_schema()
assert ker.metadata == {"fw": "dego-0.1.0", "hw": "dego-v1", "updated": "2026-12-23"}, ker.metadata
assert ker.packet_size == 83

stream = data[253:]
pending.extend(stream[i : i + 64] for i in range(0, len(stream), 64))  # USB の 64 バイトずつ
frames = []
while pending:
    frames += ker._read_all()
assert len(frames) == 300, len(frames)
for n, f in enumerate(frames):
    assert f["seq"] == n and f["timestamp"] == n * 2000 and f["error_mask"] == n
    assert f["angles"] == [n * 0.5 - i * 10 for i in range(16)]
    assert (f["status"], f["usb_mv"], f["enc_mv"]) == (1 | 9 << 4, 5010, 4980)
assert ker.stats()["lost"] == 0 and ker.stats()["checksum_errors"] == 0
print("上流のライブラリで読めました（300 枚）")
