#!/usr/bin/env python3
"""The setup page of a plugin (docs/PLUGINS.md, "Setup Pages"), on a running hub_daemon:
 - GET /api/plugins/:id/setup-page: the page with its sandbox headers, the .gz to a client that takes
   it, 406 to one that does not when there is no other, nothing outside the plugin's folder
 - POST /api/plugins/:id/setup-page: an address for a frame, which works once and without a sign-in
 - POST /api/plugins/:id/setup: what the plugin receives, its answer with data, the refusals
 - a call starts a plugin that is off because no device uses it, not one the user stopped
 - two calls that wait at most: the next is refused, and the Hub goes on answering
"""
import base64
import gzip
import http.client
import json
import os
import socket
import sys
import threading

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from hub_harness import HubHarness, PLUGIN_RUN_DIR  # noqa: E402

PORT = 8940
HOST_AUTH = "127.0.0.2"  # not trusted as loopback: roles apply
USERS = {"auth_enabled": True, "users": [
    {"username": "boss", "password": "boss-pw", "role": "admin"},
    {"username": "op", "password": "op-pw", "role": "user"}]}
PAGE = b"<!doctype html><p>Setup</p>"
failures = []


def check(cond, name, detail=""):
    print("  [%s] %s%s" % ("PASS" if cond else "FAIL", name, (" (%s)" % (detail,)) if detail != "" and not cond else ""))
    if not cond:
        failures.append(name)


def install(hub, pid, setup=None, files=None):
    d = os.path.join(hub.data_dir, "plugins", pid)
    os.makedirs(os.path.join(d, "bin"), exist_ok=True)
    manifest = {"id": pid, "version": "1.0.0", "entrypoint": "bin/drv", "platform": "any"}
    if setup is not None:
        manifest["setup"] = setup
    with open(os.path.join(d, "manifest.json"), "w") as f:
        json.dump(manifest, f)
    drv = os.path.join(d, "bin", "drv")
    with open(drv, "w") as f:
        f.write("#!/bin/sh\nexec sleep 300\n")
    os.chmod(drv, 0o755)
    for name, data in (files or {}).items():
        with open(os.path.join(d, name), "wb") as f:
            f.write(data)
    return d


def page(pid, accept=None):
    """(status, headers, bytes) of the setup page"""
    conn = http.client.HTTPConnection("127.0.0.1", PORT, timeout=10)
    conn.putrequest("GET", "/api/plugins/%s/setup-page" % pid, skip_accept_encoding=True)
    if accept:
        conn.putheader("Accept-Encoding", accept)
    conn.endheaders()
    r = conn.getresponse()
    data = r.read()
    conn.close()
    return r.status, r.headers, data


def pages(hub):
    print("[-] the page")
    install(hub, "both", {"page": "setup.html"}, {"setup.html": PAGE, "setup.html.gz": gzip.compress(PAGE)})
    install(hub, "packed", {"page": "setup.html"}, {"setup.html.gz": gzip.compress(PAGE)})
    install(hub, "none")
    install(hub, "missing", {"page": "setup.html"})
    install(hub, "outside", {"page": "../both/setup.html"})
    os.symlink("/etc/passwd", os.path.join(install(hub, "linked", {"page": "setup.html"}), "setup.html"))

    st, h, data = page("both")
    check(st == 200 and data == PAGE and h.get("Content-Encoding") is None, "the plain page", (st, data))
    csp = h.get("Content-Security-Policy") or ""
    check("sandbox allow-scripts;" in csp and "default-src 'none'" in csp, "its sandbox policy", csp)
    check(h.get("Cache-Control") == "no-store" and h.get("X-Content-Type-Options") == "nosniff", "not cached, not sniffed")
    for pid in ("both", "packed"):
        st, h, data = page(pid, "gzip, deflate")
        check(st == 200 and h.get("Content-Encoding") == "gzip" and gzip.decompress(data) == PAGE,
              "%s: compressed for a client that takes gzip" % pid, st)
    st, h, data = page("packed")
    check(st == 406 and h.get("Content-Encoding") is None, "only the .gz, a client without gzip: 406", (st, data))
    for pid, want in (("none", 404), ("missing", 404), ("outside", 404), ("linked", 403), ("not-there", 404)):
        st, h, data = page(pid)
        check(st == want and b"root:" not in data, "%s: %d" % (pid, want), (st, data[:80]))


def tickets(hub):
    print("[-] the address for a frame, with sign-in on")
    install(hub, "one", {"page": "setup.html"}, {"setup.html": PAGE})
    install(hub, "two", {"page": "setup.html"}, {"setup.html": b"two"})
    install(hub, "none")

    def ask(method, path, user=None, headers=None):
        conn = http.client.HTTPConnection(HOST_AUTH, PORT, timeout=10, source_address=(HOST_AUTH, 0))
        headers = dict(headers or {})
        if user:
            headers["Authorization"] = "Basic " + base64.b64encode(("%s:%s-pw" % (user, user)).encode()).decode()
        conn.request(method, path, headers=headers)
        r = conn.getresponse()
        data = r.read()
        conn.close()
        return r.status, data

    def address(pid="one"):
        st, data = ask("POST", "/api/plugins/%s/setup-page" % pid, "boss")
        return json.loads(data).get("url") if st == 200 else (st, data)

    route = "/api/plugins/one/setup-page"
    for method in ("GET", "POST"):
        check(ask(method, route)[0] == 401, "%s without a sign-in: 401" % method)
        check(ask(method, route, "op")[0] == 403, "%s as an operator: 403" % method)
    check(address("none")[0] == 404, "no page: no address")
    url = address()
    check(ask("GET", url) == (200, PAGE), "the address gives the page without a sign-in", url)
    check(ask("GET", url)[0] == 401, "only once")
    ticket = address().split("?", 1)[1]
    check(ask("GET", "/api/plugins/two/setup-page?" + ticket)[0] == 401, "not for another plugin's page")
    check(ask("GET", route + "?" + ticket)[0] == 401, "and it is used up then")
    ticket = address().split("?", 1)[1]
    check(ask("GET", "/api/plugins?" + ticket)[0] == 401, "not for another route")
    check(ask("POST", route + "?" + ticket)[0] == 401, "not for a new address")
    for bad in ("ticket=", "ticket=" + "0" * 32, "x=1&" + ticket):
        check(ask("GET", route + "?" + bad)[0] == 401, "%.12s: 401" % bad)
    other = {"Sec-Fetch-Site": "cross-site"}
    check(ask("GET", route, "boss", other)[0] == 403, "from another site: refused")
    check(ask("GET", route + "?" + ticket, None, other) == (200, PAGE), "from an app on another address, with a ticket")


def calls(hub):
    print("[-] the calls")
    install(hub, "driver", {"page": "setup.html"})
    url = "/api/plugins/driver/setup"
    st, r = hub.http_post("/api/plugins/action", {"id": "driver", "action": "stop"})
    check(st == 200, "the plugin is stopped", (st, r))
    st, r = hub.http_post(url, {"action": "scan"})
    check(st == 400 and "not running" in str(r), "a plugin the user stopped: 400", (st, r))
    st, r = hub.http_post("/api/plugins/action", {"id": "driver", "action": "start"})
    check(st == 200, "the plugin starts", (st, r))
    st, r = hub.http_post(url, {"action": "scan"})
    check(st == 400 and "no socket" in str(r), "no socket: 400", (st, r))

    path = os.path.join(PLUGIN_RUN_DIR, "driver.sock")
    sock = socket.socket(socket.AF_UNIX, socket.SOCK_DGRAM)
    sock.bind(path)
    sock.settimeout(5)
    out = {}

    def call(key, body):
        out[key] = hub.http_post(url, body, timeout=20)

    def start(key, body):
        t = threading.Thread(target=call, args=(key, body))
        t.start()
        return t, json.loads(sock.recv(65536))

    def answer(msg, **reply):
        with socket.socket(socket.AF_UNIX, socket.SOCK_DGRAM) as s:
            s.sendto(json.dumps(dict(reply, id=msg["request_id"])).encode(), os.path.join(PLUGIN_RUN_DIR, "hub.sock"))

    try:
        for bad in ([1], {}, {"action": ""}, {"action": "x" * 64}, {"action": 5}):
            st, r = hub.http_post(url, bad)
            check(st == 400, "%.40s: 400" % json.dumps(bad), (st, r))

        t, msg = start("ok", {"action": "scan", "params": {"net": "é"}})
        check(msg.get("plugin_id") == "driver" and msg.get("command") == "setup" and msg.get("action") == "scan"
              and msg.get("params") == {"net": "é"} and msg.get("request_id"), "what the plugin receives", msg)
        data = {"values": {"host": "tv.local"}, "found": ["x" * 3000, 2]}
        answer(msg, ok=True, data=data)
        t.join()
        check(out["ok"][0] == 200 and out["ok"][1].get("ok") is True and out["ok"][1].get("data") == data,
              "its answer, with data", str(out["ok"])[:200])

        t, msg = start("no", {"action": "login"})
        answer(msg, ok=False, reason="wrong_pin")
        t.join()
        check(out["no"] == (400, {"ok": False, "reason": "wrong_pin"}), "the plugin says no: 400 and its reason", out["no"])

        st, r = hub.http_post(url, {"action": "scan", "params": {"text": "x" * 9000}})
        check(st == 413, "more than a plugin reads: 413", (st, r))

        a, first = start("a", {"action": "slow", "timeout_ms": 15000})
        b, second = start("b", {"action": "slow", "timeout_ms": 15000})
        st, r = hub.http_post(url, {"action": "third"}, timeout=5)
        check(st == 409, "two calls wait: the third is refused at once", (st, r))
        st, r = hub.http_get("/api/plugins", timeout=5)
        check(st == 200, "the Hub answers other requests meanwhile", st)
        answer(first, ok=True)
        answer(second, ok=True)
        a.join()
        b.join()
        check(out["a"][0] == 200 and out["b"][0] == 200, "both get their answer", (out["a"], out["b"]))

        t, msg = start("late", {"action": "slow", "timeout_ms": 500})
        t.join()
        check(out["late"][0] == 504, "no answer in time: 504", out["late"])
        answer(msg, ok=True)
        t, msg = start("next", {"action": "scan"})
        answer(msg, ok=True, data={"n": 1})
        t.join()
        check(out["next"][0] == 200 and out["next"][1].get("data") == {"n": 1}, "a late answer is not the next call's", out["next"])
    finally:
        sock.close()
        os.unlink(path)


# Binds its socket late, as a plugin on a Hub does, and answers each call
LATE = '''#!%s
import json, os, socket, time
time.sleep(1)
s = socket.socket(socket.AF_UNIX, socket.SOCK_DGRAM)
s.bind(os.environ["HARMONY_SOCKET"])
while True:
    msg = json.loads(s.recv(65536))
    s.sendto(json.dumps({"id": msg["request_id"], "ok": True}).encode(), os.environ["HARMONY_HUB_SOCKET"])
''' % sys.executable


def unused(hub):
    print("[-] a plugin without a device, off since the Hub started")
    with open(os.path.join(install(hub, "late", {"page": "setup.html"}), "bin", "drv"), "w") as f:
        f.write(LATE)

    def state():
        return next(p for p in hub.http_get("/api/plugins")[1]["plugins"] if p["id"] == "late")

    check(state().get("unused") is True and not state()["running"], "it is off", state())
    out = []
    calls = [threading.Thread(target=lambda: out.append(hub.http_post("/api/plugins/late/setup", {"action": "scan"}, timeout=20)))
             for _ in range(2)]
    for t in calls:
        t.start()
    for t in calls:
        t.join()
    check([st for st, _ in out] == [200, 200], "two calls at once start it, both get their answer", out)
    check(state()["running"] is True, "it runs", state())


def main():
    print("[*] test_plugin_setup")
    os.makedirs(PLUGIN_RUN_DIR, exist_ok=True)
    with HubHarness(port=PORT, dry_run=False, env={"HARMONY_MOCK_PLUGINS": "1"}) as hub:
        pages(hub)
        calls(hub)
        unused(hub)
    with HubHarness(port=PORT, host=HOST_AUTH, extra_config_files={"users.json": USERS}) as hub:
        tickets(hub)
    print("[-] FAILED: " + ", ".join(failures) if failures else "[+] test_plugin_setup: all passed")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
