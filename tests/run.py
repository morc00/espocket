#!/usr/bin/env python3
"""Runs the radio and bot protocol code against each other on a PC. Needs g++."""
import hashlib
import pathlib
import subprocess
import sys
import tempfile

root = pathlib.Path(__file__).resolve().parent.parent
tx = root / "firmware/src/lib/EspNowLink"
bot = root / "EspNowRC/src"

for name in ("EspNowProto.h", "BindPhrase.h"):
    if (tx / name).read_bytes() != (bot / name).read_bytes():
        sys.exit(f"{name} differs between the firmware and the bot library")

with tempfile.TemporaryDirectory() as tmp:
    tmp = pathlib.Path(tmp)
    for source in (tx / "EspNowProto.h", tx / "EspNowTxCore.h", bot / "EspNowBotCore.h", bot / "BindPhrase.h"):
        (tmp / source.name).write_bytes(source.read_bytes())
    exe = tmp / "protocol_test"
    subprocess.check_call(["g++", "-std=c++11", "-O1", "-Wall", "-Wextra", f"-I{tmp}",
                           str(root / "tests/protocol_test.cpp"), "-o", str(exe)])
    args = []
    for phrase in ("my bind phrase", "a", "x" * 35, "x" * 36, "x" * 44, "x" * 120, "it's ok"):
        uid = hashlib.md5(f'-DMY_BINDING_PHRASE="{phrase}"'.encode()).digest()[:6].hex()
        args += [phrase, uid]
    sys.exit(subprocess.call([str(exe)] + args))
