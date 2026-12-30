"""Run the Xiaomiao game on a desktop, with a real NextWire 2 server."""

import argparse
from contextlib import ExitStack, contextmanager
import ctypes as ct
from getpass import getpass
import os
from pathlib import Path
import re
import secrets
import select
import shutil
import socket
import subprocess
import sys
import tempfile
import time
from typing import NamedTuple

from PIL import Image

HERE = Path(__file__).resolve().parent
ESP = HERE.parent
NEXT = ESP.parent / "yggdrasil" / "next"
TITLE, CONNECTING, LOADING, ROSTER, CREATE, FIELD, MENU, BAG, ERROR, TAKE, QUICK_CHAT = range(11)
UP, DOWN, LEFT, RIGHT, A, B = (1, 2, 4, 8, 16, 32)


def build(work, cleanup):
    lib = work / ("client.dll" if os.name == "nt" else "client.so")
    sources = [ESP / "src" / (name + ".cpp") for name in ("session", "input", "terrain", "render")]
    command = [
        os.getenv("CXX", "g++"),
        "-std=c++17",
        "-O2",
        "-Wall",
        "-Wextra",
        "-Werror",
        "-shared",
        "-fPIC",
        "-I",
        ESP / "src",
        *sources,
        HERE / "bridge.cpp",
        "-o",
        lib,
    ]
    if Path(command[0]).stem.lower() == "zig":
        command.insert(1, "c++")
        if os.name == "nt":
            command.extend(["-target", "x86_64-windows-gnu", "-Wl,--export-all-symbols"])
    if not shutil.which(command[0]):
        raise SystemExit("找不到 C++17 编译器。请安装 g++ 或设置 CXX。")
    subprocess.run(command, check=True)
    return load_api(lib, cleanup)


def load_api(lib, cleanup):
    api = ct.CDLL(str(lib))
    if os.name == "nt":
        # Windows locks both simulator DLLs until they are unloaded.
        from _ctypes import FreeLibrary

        cleanup.callback(FreeLibrary, api._handle)

    def bind(name, result, *inputs):
        fn = getattr(api, "xm_" + name)
        fn.restype, fn.argtypes = result, inputs

    bind("setup", None, ct.c_char_p, ct.c_char_p, ct.c_bool, ct.c_uint32)
    bind("tick", None, ct.c_uint32, ct.c_uint8)
    bind("connected", None)
    bind("fail", None)
    bind("feed", None, ct.c_char_p, ct.c_int)
    bind("drain", ct.c_int, ct.c_void_p)
    bind("frame", ct.c_void_p, ct.c_bool)
    bind("screen", ct.c_int)
    bind("map", ct.c_char_p)
    bind("notice", ct.c_char_p)
    bind("chat", ct.c_char_p)
    bind("status", None, ct.POINTER(ct.c_int64))
    return api


@contextmanager
def server(work, args):
    if args.server:
        yield args.server
        return
    go = os.getenv("GO_BIN") or shutil.which("go") or Path.home() / ".local/opt/go/bin/go"
    exe = work / ("next-server.exe" if os.name == "nt" else "next-server")
    if not exe.exists():
        if not shutil.which(go):
            raise SystemExit("启动本机世界需要 Go 1.26.1。请安装 Go 或设置 GO_BIN。")
        subprocess.run(
            [go, "build", "-mod=readonly", "-o", exe, "./cmd/next-server"],
            cwd=NEXT / "src/server",
            check=True,
        )
    world = work / "world"
    if args.save:
        data = os.getenv("XDG_DATA_HOME") or Path.home() / ".local/share"
        base = Path(data).resolve() / "yggdrasil/esp-sim"
        base.mkdir(mode=0o700, parents=True, exist_ok=True)
        world = base / "world"
        print("本机存档", world)
    command = [
        exe,
        "-listen",
        "127.0.0.1:0",
        "-savedb",
        world,
        "-terrain3d",
        NEXT / "settings/terrain3d/royalia.json",
    ]
    if not world.exists():
        command.append("-init")
    elif not all((world / filename).is_file() for filename in ("world.sqlite", "next.root")):
        raise SystemExit(f"存档不完整，请先检查 {world}")
    with subprocess.Popen(command, cwd=NEXT, stderr=subprocess.PIPE, encoding="utf-8") as proc:
        try:
            line = proc.stderr.readline()
            match = re.search(r"听=(127\.0\.0\.1:\d+)", line)
            if not match:
                raise SystemExit(line or "服务端未启动")
            yield match[1]
        finally:
            proc.terminate()
            try:
                proc.wait(timeout=4)
            except subprocess.TimeoutExpired:
                proc.kill()


class Status(NamedTuple):
    x: int
    y: int
    floor: int
    hp: int
    mp: int
    max_mp: int
    items: int
    first_box: int
    mobs: int
    drops: int
    kills: int
    coins: int
    job: int
    heroes: int
    cursor: int


class Device:
    def __init__(self, api, address, quick):
        self.api = api
        host, port = address.rsplit(":", 1)
        self.address = (host.strip("[]"), int(port))
        self.sock = None
        self.tx = ct.create_string_buffer(2048)
        self.fragment = False
        if quick:
            self.user = ("xm" + secrets.token_hex(5)).encode()
            self.password = secrets.token_hex(12).encode()
        else:
            self.user = input("测试账号 > ").strip().encode()
            self.password = getpass("测试口令 > ").encode()
        self.start(quick)

    def start(self, demo):
        self.api.xm_setup(self.user, self.password, demo, secrets.randbits(32))

    def close(self):
        if self.sock:
            self.sock.close()
            self.sock = None

    @property
    def screen(self):
        return self.api.xm_screen()

    @property
    def state(self):
        values = (ct.c_int64 * len(Status._fields))()
        self.api.xm_status(values)
        return Status(*values)

    @property
    def region(self):
        return self.api.xm_map().decode()

    def picture(self, force=False):
        address = self.api.xm_frame(force)
        if address:
            raw = ct.string_at(address, 160 * 128 * 2)
            return Image.frombytes("RGB", (160, 128), raw, "raw", "BGR;16")

    def step(self, keys=0):
        self.api.xm_tick(time.monotonic_ns() // 1_000_000, keys)
        try:
            if self.screen == CONNECTING:
                self.sock = socket.create_connection(self.address, timeout=3)
                self.sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
                self.api.xm_connected()
            if self.screen in (TITLE, ERROR):
                self.close()
            if not self.sock:
                return
            for _ in range(8):
                if not select.select([self.sock], [], [], 0)[0]:
                    break
                buf = self.sock.recv(4096)
                if not buf:
                    raise ConnectionError
                if self.fragment:
                    for i in range(0, len(buf), 3):
                        part = buf[i : i + 3]
                        self.api.xm_feed(part, len(part))
                else:
                    self.api.xm_feed(buf, len(buf))
                if self.screen == ERROR:
                    self.close()
                    return
            size = self.api.xm_drain(self.tx)
            if size:
                self.sock.sendall(self.tx.raw[:size])
        except OSError:
            self.close()
            self.api.xm_fail()


def verify(d, shots, cleanup):
    def check(label, ready, keys=0, peer=None):
        deadline = time.monotonic() + 32
        while not ready():
            if peer and peer.screen == ERROR:
                raise RuntimeError(label + " 同伴连接失败 " + peer.api.xm_notice().decode())
            if d.screen == ERROR or time.monotonic() >= deadline:
                raise RuntimeError(
                    f"{label} screen={d.screen} {d.region} {d.state} " + d.api.xm_notice().decode()
                )
            time.sleep(0.016)
            d.step(keys)
            if peer:
                peer.step()
            d.picture()
        print(label, d.region, d.state[:3], flush=True)

    def tap(*keys):
        for k in keys:
            d.step(k)
            d.step()

    def menu(option):
        d.step(B)
        check("打开菜单", lambda: d.screen == MENU, B)
        d.step()
        tap(*([DOWN] * option), A)

    def shot(name, player=d):
        picture = player.picture(True)
        if shots:
            shots.mkdir(exist_ok=True, parents=True)
            picture.resize((640, 512), Image.Resampling.NEAREST).save(shots / (name + ".png"))

    # Split even the seven-byte header. Reject an oversized packet before opening TCP.
    d.api.xm_connected()
    for byte in bytes.fromhex("81 00 00 01 00 01 04"):
        d.api.xm_feed(bytes([byte]), 1)
    assert d.screen == ERROR
    d.start(True)
    d.fragment = True
    shot("title")
    tap(A)
    check("试玩注册", lambda: d.screen == CREATE)
    shot("create")
    tap(RIGHT, LEFT, A)
    check("战士出生", lambda: d.screen == FIELD and d.region == "royalia" and d.state.items)
    shot("city")
    # Each native library owns one handheld. Load a second instance for the recipient.
    lib = Path(d.api._name)
    peer_lib = lib.with_name("peer" + lib.suffix)
    shutil.copyfile(lib, peer_lib)
    peer = Device(load_api(peer_lib, cleanup), "%s:%d" % d.address, True)
    try:
        peer.step(A)
        check("同伴注册", lambda: peer.screen == CREATE, peer=peer)
        peer.step()
        peer.step(A)
        check("同伴进城", lambda: peer.screen == FIELD, peer=peer)
        menu(2)
        assert d.screen == QUICK_CHAT
        shot("quick-chat")
        tap(UP)
        assert d.state.cursor == 5
        tap(B)
        assert d.screen == MENU and d.state.cursor == 2
        tap(B)
        assert d.screen == FIELD and not d.api.xm_chat()
        for index, phrase in enumerate(("救命", "收到", "跟我上", "掩护我", "撤退", "再见")):
            if index == 0:
                menu(2)
            else:
                d.step(B)
                d.step(B | A)
                d.step(B)
                d.step()
            assert d.screen == QUICK_CHAT and d.state.cursor == 0
            tap(*([DOWN] * index), A)
            assert d.screen == FIELD
            text = phrase.encode()
            check(
                "双端喊话 " + phrase,
                lambda: d.api.xm_chat() == peer.api.xm_chat() == text,
                peer=peer,
            )
            if index == 3:
                shot("chat-received", peer)
    finally:
        peer.close()
    tap(LEFT)
    check("单步向西", lambda: d.state.x == 47)
    menu(1)
    assert d.screen == BAG
    shot("bag")
    tap(A)
    check("卸下主手", lambda: d.state.first_box == 1)
    tap(A)
    check("装备主手", lambda: d.state.first_box == 2)
    tap(B, B)
    menu(6)
    check("上桥", lambda: d.state[:3] == (48, 46, 1))
    shot("bridge")
    menu(8)
    check("返回名册", lambda: d.screen == ROSTER)
    tap(B)
    assert d.screen == TITLE and not d.sock
    tap(A)
    check("试玩重连", lambda: d.screen == ROSTER and d.state.heroes == 1)
    tap(A)
    check("桥面重选", lambda: d.screen == FIELD and d.state.floor == 1)
    menu(6)
    check("桥下", lambda: d.state[:3] == (48, 46, 0))
    menu(0)
    check("出城", lambda: d.region == "grassland" and d.state.mobs)
    tap(B)
    check("追击施法", lambda: d.state.mp < d.state.max_mp)
    shot("hunt")
    tap(A)
    check("击杀掉落", lambda: d.state.drops)
    shot("loot")
    while d.state.drops:
        count = d.state.drops
        tap(A)
        check("拾取", lambda: d.state.drops < count)
    check("确认战利品", lambda: d.state.kills and d.state.coins >= 100 and d.state.items >= 2)
    menu(0)
    check("回城", lambda: d.region == "royalia")
    menu(8)
    check("城内下线", lambda: d.screen == ROSTER)
    for card, (job, city) in enumerate(((2, "arcana"), (3, "sylvan"), (4, "royalia"),
                                       (5, "sylvan"), (1, "royalia")), start=2):
        tap(*([DOWN] * d.state.heroes), A)
        assert d.screen == CREATE
        tap(*([RIGHT] * (card - 1)))
        if card == 4:
            shot("create-2")
        tap(A)
        check("新职业出生", lambda: d.screen == FIELD and d.region == city and d.state.job == job)
        menu(8)
        check("多页名册", lambda: d.screen == ROSTER and d.state.heroes == card)
    shot("roster")
    tap(B)


def verify_restart(d):
    d.start(False)
    d.fragment = False
    d.step(A)
    deadline = time.monotonic() + 6
    while d.screen != ROSTER:
        if d.screen == ERROR or time.monotonic() > deadline:
            raise RuntimeError("重启后登录失败 " + d.api.xm_notice().decode())
        time.sleep(0.016)
        d.step()
    assert d.state.heroes == 6
    print("重启存档后登录并读取六名角色通过")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    group = parser.add_mutually_exclusive_group()
    group.add_argument("--server", metavar="HOST:PORT", help="连接已有 next-server")
    group.add_argument("--save", action="store_true", help="独立本机存档")
    group.add_argument("--verify", action="store_true", help="无窗口联机验证")
    parser.add_argument("--shots", type=Path, help="保存验证截图")
    parser.add_argument("--scale", type=int, choices=range(1, 6), default=3, help="整数放大倍率")
    args = parser.parse_args()
    if args.shots and not args.verify:
        parser.error("--shots 需要 --verify")
    if args.server is not None:
        host, _, port = args.server.rpartition(":")
        if not host or not port.isdecimal() or not 0 < int(port) <= 65535:
            parser.error("--server 需要地址和端口，例如 127.0.0.1:54321")
    with tempfile.TemporaryDirectory(prefix="xm-sim-") as tmp, ExitStack() as cleanup:
        work = Path(tmp)
        api = build(work, cleanup)
        with server(work, args) as address:
            device = Device(api, address, not (args.server or args.save))
            try:
                if args.verify:
                    verify(device, args.shots, cleanup)
                else:
                    from window import run

                    run(device, args.scale)
            finally:
                device.close()
        if args.verify:
            with server(work, args) as address:
                host, port = address.rsplit(":", 1)
                device.address = (host, int(port))
                try:
                    verify_restart(device)
                finally:
                    device.close()
            print("小喵机模拟器验证通过")


if __name__ == "__main__":
    try:
        main()
    except KeyboardInterrupt:
        sys.exit(130)
