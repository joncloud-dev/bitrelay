// "Build your own dashboard" card: copy a ready prompt for Claude / ChatGPT,
// create class API keys (brk_…) for /api/v1, list and revoke them.
//
// The prompt never contains a key: the generated page asks for it in an input
// field, so keys stay out of chat histories. The full API guide
// (/api/v1/llms.txt) is pasted into the prompt because many chat tools cannot
// open links.
(function (global) {
  "use strict";

  const esc = s => String(s ?? "").replace(/[&<>"']/g, c => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" }[c]));
  const IDEAS = [
    "A big tile for each micro:bit with its name and latest temperature, green when online and grey when offline, plus a live line chart of the last 30 minutes with one line per micro:bit. Large text, readable on a projector.",
    "A class leaderboard: a bar for each micro:bit sorted by its latest 'steps' value, updating live, with the top three highlighted.",
    "An experiment page: pick a reading and a time range, show every micro:bit's values as a line chart, plus min / max / average per micro:bit, and a button that copies the data as CSV.",
    "A control panel: a row per micro:bit with buttons that send the command led = 1 or led = 0, and its latest reading next to it.",
  ];

  function fmtDate(s) {
    if (!s) return "—";
    const d = new Date(s);
    return isNaN(d) ? "—" : d.toLocaleDateString(undefined, { day: "numeric", month: "short", year: "numeric" });
  }
  function ago(s) {
    if (!s) return "never";
    const m = Math.round((Date.now() - new Date(s).getTime()) / 60000);
    if (m < 1) return "just now";
    if (m < 60) return m + " min ago";
    if (m < 48 * 60) return Math.round(m / 60) + " h ago";
    return Math.round(m / 1440) + " d ago";
  }

  function mount(card, opts) {
    // opts: { base(): origin, api(path, init): json, classInfo(): {id,name,devices:[name],readings:[name]} | null, setStatus(msg, kind) }
    let guide = null;
    let lastClassId = null;

    card.innerHTML =
      '<h3>Build your own dashboard<span class="sub">with Claude or ChatGPT</span></h3>' +
      '<ol class="notes dbsteps">' +
        "<li><b>Describe it</b>, then copy the prompt into Claude or ChatGPT. It holds everything the AI needs to know about this class's data, but no key.</li>" +
        "<li>Save the HTML file the AI writes (e.g. <span class=\"mono\">dashboard.html</span>) and open it in Chrome or Edge.</li>" +
        "<li><b>Create a key</b> below and paste it into the page's key field. Revoke it when you are done.</li>" +
      "</ol>" +
      '<div class="field" style="margin-top:10px"><label>What should the dashboard show?</label>' +
        '<textarea id="dbAsk" rows="3"></textarea></div>' +
      '<div class="inlineform" style="margin-top:8px">' +
        '<button class="btn primary" id="dbCopyPrompt">Copy prompt</button>' +
        '<button class="btn sm" id="dbIdea">Another idea</button>' +
        '<a class="btn sm" id="dbStarter" target="_blank" rel="noopener">Open starter dashboard ↗</a>' +
        '<a class="btn sm" id="dbGuide" target="_blank" rel="noopener">API guide ↗</a>' +
      "</div>" +
      '<p class="hint">Claude.ai artifacts and chat previews usually block calls to other websites, so the page may show no data inside the chat. ' +
        "Save it as a file and open it in the browser instead.</p>" +
      '<div class="inlineform" style="margin-top:14px;border-top:1px solid var(--border);padding-top:12px">' +
        '<div class="field"><label>Key label</label><input type="text" id="dbLabel" placeholder="Projector dashboard" maxlength="100" /></div>' +
        '<div class="field"><label>Valid for</label><select id="dbDays">' +
          '<option value="1">1 day</option><option value="7">1 week</option><option value="30" selected>30 days</option>' +
          '<option value="90">90 days</option><option value="365">1 year</option></select></div>' +
        '<label class="status" style="display:flex;gap:6px;align-items:center;padding-bottom:7px">' +
          '<input type="checkbox" id="dbCmd" /> Allow commands</label>' +
        '<button class="btn primary" id="dbCreate">Create key</button>' +
      "</div>" +
      '<div class="codebox hidden" id="dbKeyBox">' +
        "<b>API key for this class</b>" +
        '<div class="code" id="dbKeyText"></div>' +
        '<div class="row"><button class="btn sm" id="dbCopyKey">Copy key</button></div>' +
        "<p>Shown once. Paste it into your dashboard's key field. Anyone with the key can read this class's readings" +
          '<span id="dbKeyCmd"></span> until it expires or you revoke it. Don\'t paste it into a chat or a published page.</p>' +
      "</div>" +
      '<div id="dbKeys" style="margin-top:12px"></div>';

    const $ = id => card.querySelector("#" + id);
    let idea = 0;
    $("dbAsk").value = IDEAS[0];
    $("dbIdea").onclick = () => { idea = (idea + 1) % IDEAS.length; $("dbAsk").value = IDEAS[idea]; };

    function links() {
      $("dbGuide").href = opts.base() + "/api/v1/llms.txt";
      $("dbStarter").href = opts.base() + "/dashboard.html";
    }

    async function loadGuide() {
      if (guide) return guide;
      const r = await fetch(opts.base() + "/api/v1/llms.txt");
      if (!r.ok) throw new Error("API guide: " + r.status);
      guide = await r.text();
      return guide;
    }

    function buildPrompt(cls, ask, text) {
      const devs = cls.devices.length
        ? cls.devices.length + " micro:bits, named " + cls.devices.slice(0, 40).join(", ")
        : "no micro:bits have reported yet";
      const reads = cls.readings.length ? cls.readings.join(", ") : "none seen yet (the students choose the names in MakeCode, e.g. temp, light)";
      return [
        "Build me a dashboard for my class's BBC micro:bits as ONE self-contained HTML file (HTML, CSS and JavaScript, no build step, no frameworks that need installing; libraries from a CDN are fine).",
        "",
        "What I want: " + ask.trim(),
        "",
        "About the data:",
        "- API base URL: " + opts.base(),
        '- Class: "' + cls.name + '" (class id ' + cls.id + "), " + devs + ".",
        "- Reading names sent so far: " + reads + ".",
        "- The full API guide is below. Follow it exactly: endpoints, field names, the Authorization header, EventSource with ?key= for live updates.",
        "",
        "Rules:",
        "- Do not put an API key in the code. Add a key input field (type=password) at the top; remember it in localStorage. I will paste my key (it starts with brk_) there.",
        "- Until a key is entered, show a short note asking for it. If a request fails, show error.message and error.hint from the response on the page.",
        "- Load the current state with fetch first, then keep it live with EventSource on /api/v1/stream (reconnect and refill with /api/v1/readings?since=… after a gap).",
        "- Label micro:bits by their 5-letter name. Grey out ones that are offline.",
        "- Treat every value from the API as text, never HTML (use textContent).",
        "- Give me the complete file so I can save it as dashboard.html and open it in Chrome. Previews inside the chat may not be allowed to call the API; that is expected.",
        "",
        "----- API guide (" + opts.base() + "/api/v1/llms.txt) -----",
        text.trim(),
      ].join("\n");
    }

    $("dbCopyPrompt").onclick = async () => {
      const cls = opts.classInfo();
      if (!cls) { opts.setStatus("select a class first", "err"); return; }
      try {
        const text = buildPrompt(cls, $("dbAsk").value || IDEAS[0], await loadGuide());
        await navigator.clipboard.writeText(text);
        opts.setStatus("prompt copied: paste it into Claude or ChatGPT", "ok");
      } catch (e) {
        opts.setStatus(e.message, "err");
      }
    };

    $("dbCreate").onclick = async () => {
      const cls = opts.classInfo();
      if (!cls) { opts.setStatus("select a class first", "err"); return; }
      const btn = $("dbCreate");
      btn.disabled = true;
      try {
        const cmd = $("dbCmd").checked;
        const j = await opts.api("/api/microbit/keys", {
          method: "POST",
          headers: { "Content-Type": "application/json" },
          body: JSON.stringify({
            label: $("dbLabel").value.trim() || "Dashboard",
            classes: [cls.id],
            scopes: cmd ? ["read", "command"] : ["read"],
            expires_in_days: Number($("dbDays").value) || 30,
          }),
        });
        $("dbKeyText").textContent = j.key;
        $("dbKeyCmd").textContent = cmd ? " and send commands to its micro:bits" : "";
        $("dbKeyBox").classList.remove("hidden");
        $("dbLabel").value = "";
        opts.setStatus("key created", "ok");
        await renderKeys(cls.id);
      } catch (e) {
        opts.setStatus(e.message, "err");
      } finally {
        btn.disabled = false;
      }
    };
    $("dbCopyKey").onclick = () =>
      navigator.clipboard.writeText($("dbKeyText").textContent).then(() => opts.setStatus("key copied", "ok"));

    async function renderKeys(classId) {
      const box = $("dbKeys");
      let items = [];
      try {
        items = (await opts.api("/api/microbit/keys?class=" + encodeURIComponent(classId))).items || [];
      } catch (e) {
        box.innerHTML = '<div class="empty">' + esc(e.message) + "</div>";
        return;
      }
      items = items.filter(k => k.active || (k.revoked_at && Date.now() - new Date(k.revoked_at) < 7 * 864e5));
      if (!items.length) { box.innerHTML = '<div class="empty">No keys for this class yet.</div>'; return; }
      box.innerHTML = '<div style="overflow-x:auto"><table class="t"><thead><tr>' +
        "<th>Key</th><th>Label</th><th>Can</th><th>Last used</th><th>Expires</th><th></th></tr></thead><tbody>" +
        items.map(k => "<tr>" +
          '<td class="mono">' + esc(k.prefix) + "…</td>" +
          "<td>" + esc(k.label || "—") + "</td>" +
          "<td>" + (k.scopes.includes("command") ? "read + commands" : "read") + "</td>" +
          "<td>" + esc(ago(k.last_used_at)) + "</td>" +
          "<td>" + (k.active ? esc(fmtDate(k.expires_at)) : '<span class="badge bad">' + (k.revoked_at ? "revoked" : "expired") + "</span>") + "</td>" +
          "<td>" + (k.active ? '<button class="btn sm danger" data-revoke="' + esc(k.id) + '">Revoke</button>' : "") + "</td>" +
          "</tr>").join("") +
        "</tbody></table></div>";
    }

    $("dbKeys").addEventListener("click", async e => {
      const b = e.target.closest("button[data-revoke]");
      if (!b) return;
      b.disabled = true;
      try {
        await opts.api("/api/microbit/keys/" + encodeURIComponent(b.dataset.revoke), { method: "DELETE" });
        opts.setStatus("key revoked: pages using it stop at once", "ok");
        const cls = opts.classInfo();
        if (cls) await renderKeys(cls.id);
      } catch (err) {
        opts.setStatus(err.message, "err");
        b.disabled = false;
      }
    });

    return {
      // Called whenever the selected class (or its devices) changes.
      update() {
        links();
        const cls = opts.classInfo();
        card.classList.toggle("hidden", !cls);
        if (!cls) return;
        if (cls.id !== lastClassId) {
          lastClassId = cls.id;
          $("dbKeyBox").classList.add("hidden");
          renderKeys(cls.id);
        }
      },
    };
  }

  global.BitrelayDashboards = { mount };
})(window);
