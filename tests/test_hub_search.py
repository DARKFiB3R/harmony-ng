#!/usr/bin/env python3
"""
The search for the other Hubs of the network, GET /api/hubs (docs/API.md 1.11), against
hub_daemon_test and simulated Hubs that answer its mDNS question on loopback: none, one and several,
by name; this Hub left out; answers sent twice, malformed or without some records; a lost question;
a Hub with several addresses; this Hub's own discovery off; requests that share a search or find
too many waiting; a caller that goes away; other requests meanwhile; roles; a network that takes no
question; and nothing on a real network (see test_no_lan_responders.py).
tests/test_mdns_packet.c has the rules of each record.
"""

import base64
import concurrent.futures
import os
import socket
import struct
import subprocess
import sys
import tempfile
import threading
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from hub_harness import MOCK_LIB, HubHarness, build_mock_lib  # noqa: E402
from lan_guard import collect, group_listener, lan_address  # noqa: E402
from mdns_client import TYPE_A, TYPE_PTR, TYPE_SRV, TYPE_TXT, build_query, encode_name, parse_packet, query  # noqa: E402
from test_mdns import mfg_blob  # noqa: E402

PORT = 9366
MDNS_PORT = 5367
GROUP = "224.0.0.251"
SERVICE = "_harmony-ng._tcp.local"
UNIT_ID = "20140101120000-000001"
IP_RECVTTL = 12         # linux/in.h; Python's socket has no name for it
HEALTH_LIMIT_S = 1.0    # an answer of a Hub that searches meanwhile; the search takes 2 s
USERS = {"auth_enabled": True, "users": [
    {"username": "owner", "password": "pw-owner", "role": "admin"},
    {"username": "operator", "password": "pw-operator", "role": "user"}]}
# the network takes no multicast packet, as without a route
NO_MULTICAST = r"""
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <netinet/in.h>
#include <sys/socket.h>
ssize_t sendto(int fd, const void *buf, size_t len, int flags, const struct sockaddr *to, socklen_t tolen) {
    const struct sockaddr_in *in = (const struct sockaddr_in *)to;
    if (in && in->sin_family == AF_INET && IN_MULTICAST(ntohl(in->sin_addr.s_addr))) {
        errno = ENETUNREACH;
        return -1;
    }
    ssize_t (*real)(int, const void *, size_t, int, const struct sockaddr *, socklen_t) = dlsym(RTLD_NEXT, "sendto");
    return real(fd, buf, len, flags, to, tolen);
}
"""
failed = 0


def check(cond, name, detail=""):
    global failed
    if cond:
        print("  PASS %s" % name)
    else:
        failed += 1
        print("  FAIL %s %s" % (name, detail))


def hub_answer(name, unit_id=None, addresses=("192.0.2.10",), port=8089, version="4.1.1", instance=None,
               leave_out=()):
    """The answer of a simulated Hub (a function of the question's id)"""
    unit_id = unit_id or "id-" + name.lower().replace(" ", "-")
    instance = "%s.%s" % (instance or "Hub " + unit_id, SERVICE)
    host = "harmony-ng-%s.local" % unit_id
    txt = b"".join(bytes([len(t)]) + t for t in (s.encode() for s in (
        "id=" + unit_id, "ver=" + version, "api=2", "auth=0", "mqtt=0", "legacy=0", "name=" + name)))
    records = [(SERVICE, TYPE_PTR, 4500, encode_name(instance)),
               (instance, TYPE_SRV, 120, struct.pack("!HHH", 0, 0, port) + encode_name(host)),
               (instance, TYPE_TXT, 4500, txt)]
    records += [(host, TYPE_A, 120, socket.inet_aton(a)) for a in addresses]
    records = [r for r in records if r[1] not in leave_out]
    return lambda qid: build_query([], answers=records, qid=qid, flags=0x8400)


class Network:
    """Simulated Hubs on loopback: each question for the service gets every answer of `answers`"""

    def __init__(self):
        self.answers = []
        self.ignore = 0          # questions lost on the way
        self.questions = []      # (time, sender port, parsed packet)
        self.ttls = set()        # of the questions
        self.sock = group_listener(GROUP, MDNS_PORT, "127.0.0.1")
        self.sock.settimeout(0.1)
        self.sock.setsockopt(socket.IPPROTO_IP, IP_RECVTTL, 1)
        self.running = True
        self.thread = threading.Thread(target=self.serve, daemon=True)
        self.thread.start()

    def serve(self):
        while self.running:
            try:
                data, info, _, sender = self.sock.recvmsg(4096, 64)
            except socket.timeout:
                continue
            if data[2] & 0x80 or sender[1] == MDNS_PORT:
                continue    # an answer, or the Hub's own responder probing its name
            self.questions.append((time.monotonic(), sender[1], parse_packet(data)))
            self.ttls |= {struct.unpack("i", value)[0] for level, kind, value in info
                          if (level, kind) == (socket.IPPROTO_IP, socket.IP_TTL)}
            if self.ignore:
                self.ignore -= 1
                continue
            for answer in list(self.answers):
                self.sock.sendto(answer(self.questions[-1][2]["id"]) if callable(answer) else answer, sender)

    def reset(self, *answers):
        self.answers = list(answers)
        self.ignore = 0
        self.questions = []

    def close(self):
        self.running = False
        self.thread.join(5)
        self.sock.close()


def names(reply):
    st, body = reply
    return [h.get("name") for h in body.get("hubs", [])] if st == 200 else "%s %s" % (st, body)


def search(hub):
    return hub.http_get("/api/hubs")


def announced(prefix=""):
    """Whether this Hub's responder answers, with an instance name that starts with prefix"""
    return any(a.get("target", "").startswith(prefix) for r in
               query("127.0.0.1", MDNS_PORT, [(SERVICE, TYPE_PTR, True)], timeout=0.3) for a in r["answers"])


def wait_until(cond, seconds=5.0):
    deadline = time.monotonic() + seconds
    while time.monotonic() < deadline:
        if cond():
            return True
        time.sleep(0.02)
    return False


def run_answers(hub, net):
    print("[-] what the search finds")
    check(wait_until(lambda: announced("Test Hub."), 10), "this Hub's own responder answers on the same port")
    net.reset()
    start = time.monotonic()
    reply = search(hub)
    took = time.monotonic() - start
    check(reply == (200, {"ok": True, "hubs": []}), "no other Hub: an empty list, without this Hub", str(reply))
    check(1.9 <= took < 4.0, "the answers are waited for about 2 s", "%.2f s" % took)
    questions = [(q["name"], q["type"], q["unicast"]) for _, _, p in net.questions for q in p["questions"]]
    check(questions == [(SERVICE, TYPE_PTR, False)] * 2, "asked twice for the service", str(questions))
    gap = net.questions[-1][0] - net.questions[0][0] if net.questions else 0
    check(0.4 <= gap < 1.5, "the second question about 0.5 s later", "%.2f s" % gap)
    check(net.ttls == {0}, "the test build's question could not leave this host", str(net.ttls))

    net.reset(hub_answer("Bedroom", addresses=("192.0.2.21",)))
    reply = search(hub)
    check(reply == (200, {"ok": True, "hubs": [
        {"name": "Bedroom", "address": "192.0.2.21", "port": 8089, "version": "4.1.1"}]}),
          "one Hub, answering both questions: listed once", str(reply))

    net.reset(hub_answer("study", addresses=("192.0.2.23",)), hub_answer("Attic", addresses=("192.0.2.24",), port=9000),
              hub_answer("Küche", addresses=("192.0.2.25",), version="4.2.0-dev.1"),
              hub_answer("Attic", unit_id="attic-2", addresses=("192.0.2.22",)))
    reply = search(hub)
    check([(h["name"], h["address"], h["port"], h["version"]) for h in reply[1].get("hubs", [])] == [
        ("Attic", "192.0.2.22", 8089, "4.1.1"), ("Attic", "192.0.2.24", 9000, "4.1.1"),
        ("Küche", "192.0.2.25", 8089, "4.2.0-dev.1"), ("study", "192.0.2.23", 8089, "4.1.1")],
          "several Hubs by name then address, a port and a version of their own", str(reply))

    good = hub_answer("Bedroom")(0)
    net.reset(b"", b"\x00" * 5, os.urandom(200), good[:-3], good[:2] + b"\x00\x00" + good[4:],
              good[:6] + b"\xff\xff" + good[8:], b"\x84" * 1472, good + b"\x00" * 1500,
              hub_answer("No port", leave_out=(TYPE_SRV,)), hub_answer("Den"))
    reply = search(hub)
    check(names(reply) == ["Den"], "malformed and incomplete answers before a good one", str(reply))

    net.reset(hub_answer("No name", leave_out=(TYPE_TXT,), instance="Instance.1"),
              hub_answer("Tricky \x1b[31m\u202e name", addresses=("192.0.2.11",)))
    reply = search(hub)
    check(names(reply) == ["Instance.1", "Tricky \ufffd[31m\ufffd name"],
          "a Hub without a TXT record, and a name with control characters", str(reply))

    net.reset(hub_answer("Two addresses", addresses=("169.254.3.4", "127.0.0.1", "192.0.2.31")))
    reply = search(hub)
    check([h["address"] for h in reply[1].get("hubs", [])] == ["192.0.2.31"],
          "of several addresses the one that can be reached", str(reply))

    net.reset(hub_answer("Bedroom"))
    net.ignore = 1
    reply = search(hub)
    check(names(reply) == ["Bedroom"], "the first question lost: found by the second", str(reply))

    net.reset(*[hub_answer("Hub %02d" % i, addresses=("192.0.2.%d" % (100 + i),)) for i in range(20)])
    reply = search(hub)
    check(names(reply) == ["Hub %02d" % i for i in range(16)], "at most 16 Hubs", str(names(reply)))


def open_sockets(hub):
    """Sockets the Hub holds open"""
    folder = "/proc/%d/fd" % hub.proc.pid
    count = 0
    for fd in os.listdir(folder):
        try:
            count += os.readlink(os.path.join(folder, fd)).startswith("socket:")
        except OSError:
            pass    # closed meanwhile
    return count


def run_together(hub, net):
    print("[-] several requests at once")
    net.reset(hub_answer("Bedroom"))
    with concurrent.futures.ThreadPoolExecutor(max_workers=6) as pool:
        first = pool.submit(search, hub)
        check(wait_until(lambda: net.questions), "a search is under way")
        start = time.monotonic()
        health = hub.http_get("/health")
        took = time.monotonic() - start
        check(health[0] == 200 and took < HEALTH_LIMIT_S and not first.done(),
              "another request is answered meanwhile", "%s in %.2f s" % (health, took))
        off = hub.http_post("/api/poweroff", {})
        check(off[0] == 200 and announced("Test Hub.") and not first.done(),
              "and a command, and a question to this Hub's own responder", str(off))
        others = [pool.submit(search, hub) for _ in range(3)]
        replies = [f.result() for f in others]
        done = [first.result()] + [r for r in replies if r[0] == 200]
        busy = [r for r in replies if r[0] != 200]
    check(len(done) == 3 and all(names(r) == ["Bedroom"] for r in done), "two more requests get the same result",
          str(done))
    check(busy == [(503, {"ok": False, "error": "A search is already running"})], "a third one is told to come back", str(busy))
    check(len(net.questions) == 2, "one search for all of them", "%d questions" % len(net.questions))

    net.reset(hub_answer("Attic"))
    reply = search(hub)
    check(names(reply) == ["Attic"] and len(net.questions) == 2, "the next request searches again", str(reply))

    # Cancel in the browser: the connection closes, "Search again" follows at once
    net.reset(hub_answer("Den"))
    gone = socket.create_connection(("127.0.0.1", PORT), timeout=5)
    gone.sendall(b"GET /api/hubs HTTP/1.1\r\nHost: 127.0.0.1:%d\r\nConnection: close\r\n\r\n" % PORT)
    check(wait_until(lambda: net.questions), "a search whose caller goes away")
    gone.setsockopt(socket.SOL_SOCKET, socket.SO_LINGER, struct.pack("ii", 1, 0))
    gone.close()
    reply = search(hub)
    check(names(reply) == ["Den"], "a request right after a cancelled one gets the result", str(reply))
    reply = search(hub)
    check(names(reply) == ["Den"] and hub.http_get("/health")[0] == 200, "and the one after that", str(reply))

    before = open_sockets(hub)
    search(hub)
    search(hub)
    check(wait_until(lambda: open_sockets(hub) <= before), "a search leaves no socket open",
          "%d before, %d after" % (before, open_sockets(hub)))


def run_settings(hub, net):
    print("[-] this Hub renamed, and with its own discovery off")
    net.reset(hub_answer("Bedroom"))
    st, _ = hub.http_post("/api/settings", {"hub_name": "Renamed"})
    check(st == 200 and wait_until(lambda: announced("Renamed."), 10), "renamed", str(st))
    reply = search(hub)
    check(names(reply) == ["Bedroom"], "this Hub is left out under its new name", str(reply))
    st, _ = hub.http_post("/api/settings", {"mdns_enabled": False})
    check(st == 200 and wait_until(lambda: not announced("Renamed.")), "discovery off", str(st))
    reply = search(hub)
    check(names(reply) == ["Bedroom"], "the search works without this Hub's own responder", str(reply))


def run_roles(net):
    print("[-] roles")
    net.reset(hub_answer("Bedroom"))

    def login(user):
        return {"Authorization": "Basic " + base64.b64encode(("%s:pw-%s" % (user, user)).encode()).decode()}

    with HubHarness(port=PORT, host="127.0.0.2", args=["--mdns-port", str(MDNS_PORT)],
                    extra_config_files={"users.json": USERS}) as hub:
        check(hub.http_get("/api/hubs")[0] == 401 and not net.questions, "without a login: 401, and no search")
        for user in ("owner", "operator"):
            reply = hub.http_get("/api/hubs", headers=login(user))
            check(names(reply) == ["Bedroom"], "the %s sees the list" % user, str(reply))
        # this Hub has no unit id here (no mfg file): it still knows itself
        check(wait_until(lambda: announced("Test Hub."), 10), "a Hub without a unit id announces itself")
        reply = hub.http_get("/api/hubs", headers=login("operator"))
        check(names(reply) == ["Bedroom"], "and leaves itself out", str(reply))


def run_no_network(net):
    print("[-] a network that takes no question")
    net.reset(hub_answer("Bedroom"))
    with tempfile.TemporaryDirectory(prefix="hub_search_") as tmp:
        src, lib = os.path.join(tmp, "no_multicast.c"), os.path.join(tmp, "no_multicast.so")
        with open(src, "w") as f:
            f.write(NO_MULTICAST)
        subprocess.run(["gcc", "-O1", "-fPIC", "-shared", "-o", lib, src, "-ldl"], check=True)
        build_mock_lib()
        with HubHarness(port=PORT, args=["--mdns-port", str(MDNS_PORT)],
                        env={"LD_PRELOAD": "%s:%s" % (lib, MOCK_LIB)}) as hub:
            reply = search(hub)
            check(reply == (500, {"ok": False, "error": "The network could not be searched"}) and not net.questions,
                  "an error, not an empty list", str(reply))


def run_quiet():
    print("[-] the test build stays off the real network")
    lan = lan_address()
    lan_l = group_listener(GROUP, MDNS_PORT, lan) if lan else None
    std_l = group_listener(GROUP, 5353, "127.0.0.1")
    is_question = lambda data: b"_harmony-ng" in data and not data[2] & 0x80  # noqa: E731
    if lan_l:
        with HubHarness(port=PORT, args=["--mdns-port", str(MDNS_PORT)]) as hub:
            search(hub)
            got = collect(lan_l, 0.3, is_question)
            check(got == [], "no question on the LAN interface", str(got[:1]))
        lan_l.close()
    else:
        print("  (no LAN interface on this host: LAN check skipped)")
    with HubHarness(port=PORT) as hub:
        start = time.monotonic()
        reply = search(hub)
        took = time.monotonic() - start
        got = collect(std_l, 0.3, is_question)
        check(reply == (200, {"ok": True, "hubs": []}) and took < 1.0 and got == [],
              "without a test port: an empty list at once, no question", "%s in %.2f s, %s" % (reply, took, got[:1]))
    std_l.close()


def main():
    print("[-] test_hub_search: GET /api/hubs")
    net = Network()
    with tempfile.NamedTemporaryFile(prefix="mfg_", suffix=".bin", delete=False) as f:
        f.write(mfg_blob(UNIT_ID))
    try:
        with HubHarness(port=PORT, args=["--mfg-file", f.name, "--mdns-port", str(MDNS_PORT)]) as hub:
            run_answers(hub, net)
            run_together(hub, net)
            run_settings(hub, net)
        run_roles(net)
        run_no_network(net)
    finally:
        net.close()
        os.unlink(f.name)
    run_quiet()
    print("\n%s" % ("%d check(s) failed" % failed if failed else "all Hub search checks passed"))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
