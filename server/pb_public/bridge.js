// USB bridge for Bitrelay Classroom: a micro:bit V2 running the bridge program
// (makecode/bridge, served as bitrelay-bridge.hex) is plugged into this computer
// or Android phone; this page relays the student 'J' radio frames it hears to
// POST /api/microbit/relay and writes the 'K' replies back. WebUSB + DAPLink
// serial via vendored DAPjs (vendor/dap.umd.js), so desktop Chrome/Edge and
// Android Chrome share one path. Frames are end-to-end OSCORE between each
// student micro:bit and the server: this page only ever sees ciphertext.
//
// Serial line protocol (115200 8N1, '\n'-terminated):
//   bridge -> page: "J <hex frame> <rssi>", "I <version> <group>"
//   page -> bridge: "K <hex frame>", "G <0..255>", "?"
(function (global) {
  "use strict";

  const VENDOR_ID = 0x0d28;          // Arm/DAPLink (micro:bit)
  const BAUD = 115200;
  const BATCH_MAX = 16;              // server limit per request
  const QUEUE_MAX = 64;              // frames waiting while the server is unreachable
  const FRAME_MAX_AGE_MS = 5 * 60e3; // older queued frames are dropped
  const WRITE_CHUNK = 62;            // DAPLink serial write: 64-byte packet - cmd - len
  const POLL_IDLE_MS = 15;
  const LOG_MAX = 80;
  const INFO_RETRY_MS = 2500;        // re-ask "?" until the bridge answers (it may still be booting)
  const INFO_TRIES = 8;             // ~20 s: a cold-plugged micro:bit took 7 s to answer
  const AUTO_KEY = "bitrelay_bridge_auto";
  const GROUP_KEY = "bitrelay_bridge_group";

  const enc = s => String(s ?? "").replace(/[&<>"']/g, c => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" }[c]));
  const sleep = ms => new Promise(r => setTimeout(r, ms));

  function hexToB64(hex) {
    let bin = "";
    for (let i = 0; i < hex.length; i += 2) bin += String.fromCharCode(parseInt(hex.substr(i, 2), 16));
    return btoa(bin);
  }

  function b64ToHex(b64) {
    const bin = atob(b64);
    let hex = "";
    for (let i = 0; i < bin.length; i++) hex += bin.charCodeAt(i).toString(16).padStart(2, "0");
    return hex;
  }

  function supported() {
    return typeof navigator !== "undefined" && "usb" in navigator && typeof global.DAPjs !== "undefined";
  }

  function unsupportedHtml() {
    const insecure = typeof isSecureContext !== "undefined" && !isSecureContext;
    return '<h3>USB bridge</h3><div class="empty">' + (insecure
      ? "USB needs a secure page: open this site over https:// (or on localhost)."
      : "This browser cannot talk to USB devices. Use <b>Chrome or Edge</b> on a computer, or " +
        "<b>Chrome on Android</b> (with a USB-OTG cable). iPhone and iPad (any browser), Firefox and " +
        "Safari are not supported.") + "</div>";
  }

  /**
   * Mounts the bridge panel into root.
   * opts.relay(body) -> Promise<Response>: POSTs body to /api/microbit/relay with the teacher's auth.
   * opts.hexUrl: URL of the prebuilt bridge program.
   * opts.onRelayed(): called after a batch got replies (e.g. to refresh the class view).
   */
  function mount(root, opts) {
    if (!supported()) {
      root.innerHTML = unsupportedHtml();
      return null;
    }

    const s = {
      device: null, dap: null, gen: 0, loop: null,
      lineBuf: "", writeQ: [], queue: [], inflight: false,
      backoffMs: 0, backoffUntil: 0, backoffTimer: null,
      up: 0, down: 0, errors: 0, dropped: 0, rtt: null,
      info: null, infoTimer: null, busy: false, wakeLock: null,
      group: Math.max(0, Math.min(255, parseInt(localStorage.getItem(GROUP_KEY) || "0", 10) || 0)),
    };

    root.innerHTML =
      '<h3>USB bridge<span class="spacer"></span><span class="badge" data-b="state">off</span></h3>' +
      '<p class="hint" style="margin:0 0 8px">No gateway? Plug a micro:bit <b>V2</b> running the bridge program into ' +
        "this computer or Android phone. It relays every student micro:bit in radio range to the server. " +
        "Keep this tab open and in front while class is running.</p>" +
      '<div class="inlineform" style="margin-top:4px">' +
        '<button class="btn primary" data-b="connect">Connect micro:bit</button>' +
        '<button class="btn hidden" data-b="stop">Stop</button>' +
        '<div class="field"><label>Radio group</label><input type="number" data-b="group" min="0" max="255" style="width:80px" /></div>' +
        '<button class="btn" data-b="setgroup">Set</button>' +
      "</div>" +
      '<div class="inlineform">' +
        '<button class="btn" data-b="flash">Flash bridge program</button>' +
        '<a class="btn sm" data-b="download" download="bitrelay-bridge.hex">Download .hex</a>' +
        '<progress data-b="progress" class="hidden" max="1" value="0" style="width:140px"></progress>' +
      "</div>" +
      '<div class="brwarn hidden" data-b="warn"></div>' +
      '<div class="ident brstats" data-b="stats" style="margin-top:12px"></div>' +
      '<pre class="brlog" data-b="log"></pre>';

    const el = name => root.querySelector('[data-b="' + name + '"]');
    el("group").value = s.group;
    el("download").href = opts.hexUrl;

    function log(msg, kind) {
      const pre = el("log");
      const line = document.createElement("div");
      if (kind) line.className = kind;
      line.textContent = new Date().toLocaleTimeString() + "  " + msg;
      pre.appendChild(line);
      while (pre.childNodes.length > LOG_MAX) pre.removeChild(pre.firstChild);
      pre.scrollTop = pre.scrollHeight;
    }

    let warnKind = "";
    function warn(msg, kind) {
      warnKind = msg ? kind || "" : "";
      el("warn").textContent = msg || "";
      el("warn").classList.toggle("hidden", !msg);
    }

    function render() {
      const on = !!s.dap;
      const st = el("state");
      let label = "off", cls = "";
      if (s.busy) { label = "flashing"; cls = "warn"; }
      else if (on && s.backoffUntil > Date.now()) { label = "server retry"; cls = "warn"; }
      else if (on && s.info) { label = "bridging"; cls = "ok"; }
      else if (on) { label = "connected"; cls = "warn"; }
      else if (localStorage.getItem(AUTO_KEY) === "1") { label = "unplugged"; cls = "bad"; }
      st.textContent = label;
      st.className = "badge" + (cls ? " " + cls : "");
      el("connect").classList.toggle("hidden", on);
      el("stop").classList.toggle("hidden", !on && localStorage.getItem(AUTO_KEY) !== "1");
      el("flash").disabled = s.busy;
      const kv = (k, v) => '<div class="kv"><div class="k">' + k + '</div><div class="v">' + v + "</div></div>";
      el("stats").innerHTML =
        kv("Frames up", s.up) + kv("Replies down", s.down) + kv("Queued", s.queue.length) +
        kv("Last RTT", s.rtt == null ? "—" : s.rtt + " ms") + kv("Errors", s.errors + (s.dropped ? " (" + s.dropped + " dropped)" : "")) +
        kv("Bridge", s.info ? "v" + enc(s.info.version) + ", group " + enc(s.info.group) : "—");
    }

    // ---- USB I/O: one loop owns the DAPLink so reads and chunked writes never interleave.

    function writeLine(line) {
      const data = line + "\n";
      for (let i = 0; i < data.length; i += WRITE_CHUNK) s.writeQ.push(data.slice(i, i + WRITE_CHUNK));
    }

    async function ioLoop(gen, dap) {
      const dec = new TextDecoder();
      while (gen === s.gen) {
        try {
          if (s.writeQ.length) {
            await dap.serialWrite(s.writeQ.shift());
            continue;
          }
          const buf = await dap.serialRead();
          if (buf && buf.byteLength) {
            onSerial(dec.decode(buf));
            continue;
          }
          await sleep(POLL_IDLE_MS);
        } catch (e) {
          if (gen !== s.gen) break;
          if (!s.device || !s.device.opened) {
            lost("USB connection lost");
            break;
          }
          s.errors++;
          log("USB: " + (e && e.message || e), "err");
          await sleep(250);
        }
      }
    }

    function onSerial(text) {
      s.lineBuf += text;
      if (s.lineBuf.length > 4096) s.lineBuf = s.lineBuf.slice(-512);
      let i;
      while ((i = s.lineBuf.indexOf("\n")) >= 0) {
        const line = s.lineBuf.slice(0, i).trim();
        s.lineBuf = s.lineBuf.slice(i + 1);
        if (line) onLine(line);
      }
    }

    function onLine(line) {
      const p = line.split(/\s+/);
      if (p[0] === "J" && p[1] && /^4[aA]([0-9a-fA-F]{2}){5,60}$/.test(p[1])) {
        if (s.queue.length >= QUEUE_MAX) { s.queue.shift(); s.dropped++; }
        const rssi = parseInt(p[2], 10);
        s.queue.push({ hex: p[1].toLowerCase(), rssi: isNaN(rssi) ? undefined : rssi, t: Date.now() });
        pump();
      } else if (p[0] === "I" && p.length >= 3) {
        const first = !s.info;
        s.info = { version: p[1], group: p[2] };
        clearTimeout(s.infoTimer);
        if (first) log("bridge program v" + p[1] + " on radio group " + p[2], "ok");
        // A G sent while the micro:bit was still booting is lost: reconcile on every I.
        if (String(s.group) !== p[2]) writeLine("G " + s.group);
        warn("");
      } else {
        log("ignored serial line: " + line.slice(0, 60));
      }
      render();
    }

    // ---- Relay: at most one request in flight; frames that arrive meanwhile form the next batch.

    function scheduleRetry() {
      clearTimeout(s.backoffTimer);
      s.backoffTimer = setTimeout(() => { render(); pump(); }, Math.max(0, s.backoffUntil - Date.now()));
    }

    function backoff() {
      s.backoffMs = Math.min(30000, Math.max(1000, s.backoffMs * 2));
      s.backoffUntil = Date.now() + s.backoffMs;
      scheduleRetry();
    }

    function pump() {
      if (s.inflight || !s.queue.length) return;
      if (Date.now() < s.backoffUntil) return;
      const now = Date.now();
      const fresh = s.queue.filter(f => now - f.t <= FRAME_MAX_AGE_MS);
      s.dropped += s.queue.length - fresh.length;
      s.queue = fresh;
      if (!s.queue.length) return;

      const batch = s.queue.splice(0, BATCH_MAX);
      const body = {
        frames: batch.map(f => {
          const o = { f: hexToB64(f.hex), a: Math.max(0, now - f.t) };
          if (f.rssi !== undefined) o.r = f.rssi;
          return o;
        }),
      };
      s.inflight = true;
      const t0 = performance.now();
      Promise.resolve()
        .then(() => opts.relay(body))
        .then(async res => {
          if (res.ok) {
            const j = await res.json();
            s.rtt = Math.round(performance.now() - t0);
            s.up += batch.length;
            if (s.backoffMs) log("server reachable again", "ok");
            s.backoffMs = 0;
            s.backoffUntil = 0;
            const resp = j.responses || [];
            for (const r of resp) {
              if (!r.f || !s.dap) continue;
              writeLine("K " + b64ToHex(r.f));
              s.down++;
            }
            if (resp.length && opts.onRelayed) opts.onRelayed();
            return;
          }
          let msg = "";
          try { msg = (await res.json()).message || ""; } catch { /* not JSON */ }
          s.errors++;
          if (res.status === 429 || res.status >= 500) {
            s.queue = batch.concat(s.queue).slice(-QUEUE_MAX);
            backoff();
            log("server " + res.status + (msg ? " " + msg : "") + "; retrying in " + Math.round(s.backoffMs / 1000) + " s", "err");
          } else {
            s.dropped += batch.length;
            log("server " + res.status + (msg ? " " + msg : "") + "; " + batch.length + " frame(s) dropped", "err");
            if (res.status === 401 || res.status === 403) warn("The server refused the relay: sign in as a teacher of a school (Account).");
          }
        })
        .catch(e => {
          s.errors++;
          s.queue = batch.concat(s.queue).slice(-QUEUE_MAX);
          backoff();
          log("relay failed: " + (e && e.message || e) + "; retrying in " + Math.round(s.backoffMs / 1000) + " s", "err");
        })
        .finally(() => {
          s.inflight = false;
          render();
          pump();
        });
    }

    // ---- Connection lifecycle

    async function open(device) {
      if (s.dap || s.busy) return;
      const transport = new global.DAPjs.WebUSB(device);
      const dap = new global.DAPjs.DAPLink(transport);
      await dap.connect();
      await dap.setSerialBaudrate(BAUD);
      s.device = device;
      s.dap = dap;
      s.info = null;
      s.lineBuf = "";
      s.writeQ = [];
      const gen = ++s.gen;
      s.loop = ioLoop(gen, dap);
      localStorage.setItem(AUTO_KEY, "1");
      askInfo(dap, 1);
      log("connected to micro:bit " + (device.serialNumber || "").slice(0, 8) + "…", "ok");
      acquireWakeLock();
      render();
    }

    // Asks "?" until an "I" arrives; the answer's group is then reconciled with s.group.
    function askInfo(dap, attempt) {
      clearTimeout(s.infoTimer);
      if (s.dap !== dap || s.info) return;
      if (attempt > INFO_TRIES) {
        warn("The micro:bit did not answer. Is the bridge program on it? Use “Flash bridge program”.");
        log("no answer from the bridge program", "err");
        return;
      }
      writeLine("?");
      s.infoTimer = setTimeout(() => askInfo(dap, attempt + 1), INFO_RETRY_MS);
    }

    async function close() {
      const dap = s.dap;
      s.gen++;
      s.dap = null;
      s.info = null;
      clearTimeout(s.infoTimer);
      if (s.loop) { try { await s.loop; } catch { /* ignore */ } }
      s.loop = null;
      if (dap) { try { await dap.disconnect(); } catch { /* unplugged */ } }
    }

    function lost(why) {
      s.gen++;
      s.dap = null;
      s.info = null;
      s.loop = null;
      log(why + ". Plug it back in: bridging resumes automatically.", "err");
      render();
    }

    async function connectClicked() {
      try {
        const device = await navigator.usb.requestDevice({ filters: [{ vendorId: VENDOR_ID }] });
        await open(device);
      } catch (e) {
        if (e && e.name === "NotFoundError") return; // chooser cancelled
        log("connect failed: " + (e && e.message || e), "err");
        if (e && /claim|Unable to claim|in use/i.test(e.message || "")) {
          warn("The micro:bit is in use by another tab or program (MakeCode, a serial monitor). Close it and try again.");
        }
        render();
      }
    }

    async function stopClicked() {
      localStorage.setItem(AUTO_KEY, "0");
      await close();
      releaseWakeLock();
      warn("");
      log("bridge stopped");
      render();
    }

    async function tryAutoOpen() {
      if (localStorage.getItem(AUTO_KEY) !== "1" || s.dap || s.busy) return;
      const devices = (await navigator.usb.getDevices()).filter(d => d.vendorId === VENDOR_ID);
      for (const d of devices) {
        try {
          await open(d);
          return;
        } catch (e) {
          log("reconnect failed: " + (e && e.message || e), "err");
        }
      }
      render();
    }

    navigator.usb.addEventListener("disconnect", e => {
      if (e.device === s.device && s.dap) {
        s.device = null;
        lost("micro:bit unplugged");
      }
    });
    navigator.usb.addEventListener("connect", e => {
      if (e.device.vendorId !== VENDOR_ID) return;
      setTimeout(() => tryAutoOpen().catch(() => {}), 500); // let DAPLink finish enumerating
    });

    // ---- Flashing the bridge program (DAPLink drag-and-drop protocol over WebUSB)

    async function flashClicked() {
      if (s.busy) return;
      let device = s.device;
      try {
        if (!device) device = await navigator.usb.requestDevice({ filters: [{ vendorId: VENDOR_ID }] });
      } catch (e) {
        return; // chooser cancelled
      }
      s.busy = true;
      render();
      const bar = el("progress");
      try {
        const res = await fetch(opts.hexUrl, { cache: "no-cache" });
        if (!res.ok) throw new Error("download " + res.status);
        const hex = await res.arrayBuffer();
        const wasBridging = !!s.dap;
        await close();
        const dap = new global.DAPjs.DAPLink(new global.DAPjs.WebUSB(device));
        await dap.connect();
        bar.value = 0;
        bar.classList.remove("hidden");
        dap.on(global.DAPjs.DAPLink.EVENT_PROGRESS, p => { bar.value = p; });
        log("flashing bridge program (about 20 seconds)…");
        await dap.flash(hex);
        try { await dap.disconnect(); } catch { /* resets */ }
        log("bridge program flashed", "ok");
        s.busy = false;
        localStorage.setItem(AUTO_KEY, "1");
        await sleep(1500);
        if (!s.dap) {
          try { await open(device); } catch { await tryAutoOpen(); }
        }
        if (!wasBridging) log("bridging started");
      } catch (e) {
        log("flash failed: " + (e && e.message || e) + ". You can drag the downloaded .hex onto the MICROBIT drive instead.", "err");
        warn("Flashing failed. Is it a micro:bit V2? Download the .hex and drag it onto the MICROBIT drive.");
      } finally {
        s.busy = false;
        bar.classList.add("hidden");
        render();
      }
    }

    // ---- Keep the screen (and tab) awake while bridging

    async function acquireWakeLock() {
      if (!("wakeLock" in navigator) || s.wakeLock || document.visibilityState !== "visible") return;
      try {
        s.wakeLock = await navigator.wakeLock.request("screen");
        s.wakeLock.addEventListener("release", () => { s.wakeLock = null; });
      } catch { /* denied, e.g. battery saver */ }
    }

    function releaseWakeLock() {
      if (s.wakeLock) { s.wakeLock.release().catch(() => {}); s.wakeLock = null; }
    }

    document.addEventListener("visibilitychange", () => {
      if (!s.dap) return;
      if (document.visibilityState === "visible") {
        acquireWakeLock();
        if (warnKind === "hidden") warn("");
      } else {
        log("tab hidden: the browser may slow the bridge down. Keep this tab in front.", "err");
        warn("This tab was in the background, so relaying may have been slow. Keep it in front while class is running.", "hidden");
      }
    });

    window.addEventListener("beforeunload", e => {
      if (s.dap) { e.preventDefault(); e.returnValue = ""; }
    });

    // ---- Controls

    el("connect").onclick = connectClicked;
    el("stop").onclick = stopClicked;
    el("flash").onclick = flashClicked;
    el("setgroup").onclick = () => {
      const g = parseInt(el("group").value, 10);
      if (isNaN(g) || g < 0 || g > 255) { el("group").value = s.group; return; }
      s.group = g;
      localStorage.setItem(GROUP_KEY, String(g));
      if (s.dap) writeLine("G " + g);
      log("radio group " + g);
      render();
    };

    render();
    tryAutoOpen().catch(e => log("reconnect failed: " + (e && e.message || e), "err"));

    return { stop: stopClicked, state: s };
  }

  global.BitrelayBridge = { mount, supported };
})(typeof window !== "undefined" ? window : globalThis);
