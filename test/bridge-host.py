#!/usr/bin/env python3
"""Desktop stand-in for the browser USB bridge.

Reads "J <hex> <rssi>" lines from a bridge micro:bit (makecode/bridge), relays
the frames to POST /api/microbit/relay with a teacher token, and writes the
"K <hex>" replies back. Needs pyserial (pip install pyserial); HTTP is stdlib.

  BITRELAY_TOKEN=<teacher token> test/bridge-host.py --port /dev/cu.usbmodem1102
  test/bridge-host.py --port COM5 --email teacher@school.example   # asks for the password

Token: --token, $BITRELAY_TOKEN, or --email (password from $BITRELAY_PASSWORD
or a prompt), refreshed every 30 minutes.
"""

import argparse
import base64
import getpass
import json
import os
import sys
import time
import urllib.error
import urllib.request

import serial  # pyserial

BATCH_MAX = 16
BATCH_WAIT = 0.1  # s to collect more frames after the first
REFRESH_EVERY = 30 * 60


def log(*a):
    print(time.strftime("%H:%M:%S"), *a, flush=True)


class Server:
    def __init__(self, base, token=None, email=None, password=None, collection="users"):
        self.base = base.rstrip("/")
        self.token = token
        self.email = email
        self.password = password
        self.collection = collection
        self.refreshed = time.monotonic()
        if not self.token:
            self.login()

    def _post(self, path, body, auth=True):
        req = urllib.request.Request(
            self.base + path,
            data=json.dumps(body).encode(),
            headers={"Content-Type": "application/json"},
            method="POST",
        )
        if auth and self.token:
            req.add_header("Authorization", self.token)
        with urllib.request.urlopen(req, timeout=15) as r:
            return json.load(r)

    def login(self):
        out = self._post(
            f"/api/collections/{self.collection}/auth-with-password",
            {"identity": self.email, "password": self.password},
            auth=False,
        )
        self.token = out["token"]
        self.refreshed = time.monotonic()
        log("logged in as", out.get("record", {}).get("email", self.email))

    def maybe_refresh(self):
        if time.monotonic() - self.refreshed < REFRESH_EVERY:
            return
        try:
            out = self._post(f"/api/collections/{self.collection}/auth-refresh", {})
            self.token = out["token"]
            self.refreshed = time.monotonic()
            log("token refreshed")
        except urllib.error.HTTPError as e:
            log("token refresh failed:", e.code)
            if self.email and self.password:
                self.login()

    def relay(self, frames):
        """frames: [(bytes, rssi, received_monotonic)] -> [(serial, bytes)]"""
        now = time.monotonic()
        body = {
            "frames": [
                {"f": base64.b64encode(f).decode(), "r": rssi, "a": int((now - t) * 1000)}
                for f, rssi, t in frames
            ]
        }
        out = self._post("/api/microbit/relay", body)
        return [(r["s"], base64.b64decode(r["f"])) for r in out.get("responses", [])]


def parse_j(line):
    parts = line.split()
    if len(parts) < 2 or parts[0] != "J":
        return None
    try:
        frame = bytes.fromhex(parts[1])
        rssi = int(parts[2]) if len(parts) > 2 else None
    except ValueError:
        return None
    return frame, rssi


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--port", required=True, help="bridge micro:bit serial port")
    ap.add_argument("--server", default="https://bitrelay.fly.dev")
    ap.add_argument("--token", default=os.environ.get("BITRELAY_TOKEN"))
    ap.add_argument("--email")
    ap.add_argument("--collection", default="users", help="auth collection (_superusers for admin)")
    ap.add_argument("--group", type=int, help="set the bridge radio group (G command)")
    args = ap.parse_args()

    password = None
    if not args.token:
        if not args.email:
            sys.exit("need --token, $BITRELAY_TOKEN or --email")
        password = os.environ.get("BITRELAY_PASSWORD") or getpass.getpass(f"password for {args.email}: ")
    srv = Server(args.server, args.token, args.email, password, args.collection)

    ser = serial.Serial(args.port, 115200, timeout=0.02)
    ser.reset_input_buffer()
    if args.group is not None:
        ser.write(f"G {args.group}\n".encode())
    ser.write(b"?\n")

    buf = b""
    pending = []  # (frame, rssi, t)
    first_at = None
    up = down = errors = 0
    backoff_until = 0.0

    while True:
        chunk = ser.read(256)
        if chunk:
            buf += chunk
            while b"\n" in buf:
                raw, buf = buf.split(b"\n", 1)
                line = raw.decode("ascii", "replace").strip()
                if not line:
                    continue
                if line.startswith("I "):
                    log("bridge ready:", line)
                    continue
                j = parse_j(line)
                if j is None:
                    log("ignored:", line[:80])
                    continue
                if not pending:
                    first_at = time.monotonic()
                pending.append((j[0], j[1], time.monotonic()))

        now = time.monotonic()
        if pending and now >= backoff_until and (
            len(pending) >= BATCH_MAX or now - first_at >= BATCH_WAIT
        ):
            batch, pending = pending[:BATCH_MAX], pending[BATCH_MAX:]
            first_at = now if pending else None
            srv.maybe_refresh()
            t0 = time.monotonic()
            try:
                resps = srv.relay(batch)
            except urllib.error.HTTPError as e:
                errors += 1
                detail = e.read()[:200].decode("utf-8", "replace")
                log(f"relay HTTP {e.code}: {detail.strip()}")
                if e.code == 401 and srv.email and srv.password:
                    srv.login()
                    pending = batch + pending
                elif e.code == 429 or e.code >= 500:
                    backoff_until = time.monotonic() + 2.0
                    pending = batch + pending  # retry; OSCORE replay check drops duplicates
                continue
            except (urllib.error.URLError, OSError) as e:
                errors += 1
                log("relay failed:", e)
                backoff_until = time.monotonic() + 2.0
                pending = batch + pending
                continue
            rtt = (time.monotonic() - t0) * 1000
            up += len(batch)
            for serial_no, kf in resps:
                ser.write(b"K " + kf.hex().encode() + b"\n")
                down += 1
            log(
                f"relayed {len(batch)} -> {len(resps)} reply(s) in {rtt:.0f} ms"
                f" (up {up}, down {down}, errors {errors})"
                + "".join(f" [serial {s:08x} {len(k)} B]" for s, k in resps)
            )


if __name__ == "__main__":
    try:
        main()
    except KeyboardInterrupt:
        pass
