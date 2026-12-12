# Build your own class dashboard

Bitrelay can give your class's micro:bit data to any web page, so you can make the dashboard
you want: a projector view, a leaderboard, an experiment chart, a control panel. You do not need to
program: describe it to Claude or ChatGPT and they write the page for you.

## Quick start

1. Open the teacher page and select the class.
2. In **Build your own dashboard**, describe what you want (or press **Another idea**), then
   **Copy prompt**.
3. Paste the prompt into Claude or ChatGPT. Ask for changes until you like it.
4. Save the HTML file it gives you (for example `dashboard.html`) and open it in Chrome or Edge.
5. Back in the teacher page, **Create key** (choose how long it is valid and whether it may send
   commands) and paste the key into the dashboard's key field.

Don't want to use AI? **Open starter dashboard** has a ready-made page: live tiles per micro:bit
plus a chart of any reading.

## What's in the prompt

- The server address, the class's name and id, its micro:bits' 5-letter names (e.g. `zuvip`, the
  same names MakeCode shows) and the reading names the class has sent.
- The full API guide ([`/api/v1/llms.txt`](https://bitrelay.fly.dev/api/v1/llms.txt)), so the AI
  doesn't need to open any links.
- Rules that make the page safe and robust: no key written into the code, errors shown on the page,
  values treated as text.

The prompt never contains your key.

## Why the page may show nothing inside the chat

Claude.ai artifacts and most chat previews block a page from calling other websites. The page is
fine; save it as a file and open it in the browser. (A Claude connector that works inside artifacts
is planned: see `PLAN-DASHBOARD-API.md`, Phase 3.)

Pages also work from GitHub Pages, Netlify, your school's website, Jupyter or Observable notebooks,
and Google Apps Script. The API accepts calls from any website.

## Keys and privacy

- A key reads **one class**: its micro:bits' readings, names and command state. Keys never see
  student names (Bitrelay stores none), other classes or account details.
- **Commands** are off by default. A key with commands can make the class's micro:bits run their
  `on bitrelay command` blocks.
- Anyone holding the key, or a page with the key saved in it, can read the class's data until the
  key expires or you **Revoke** it. Revoking takes effect at once, also for live pages.
- Keys follow your school membership: if you leave the school, your keys stop working.
- Keys are stored only as a hash on the server. If you lose one, create a new one.

## For developers

- Guide: `GET /api/v1/llms.txt`. OpenAPI 3.1: `GET /api/v1/openapi.json`.
- Auth: `Authorization: Bearer brk_…`, or `?key=brk_…` for `EventSource`.
- `GET /api/v1/devices`: current state; `GET /api/v1/readings?since=1h`: history in long format;
  `GET /api/v1/readings.csv`: the same as CSV; `GET /api/v1/stream`: live Server-Sent Events;
  `POST /api/v1/devices/{id|name}/commands`.
- Keys: `POST/GET /api/microbit/keys`, `DELETE /api/microbit/keys/{id}` (teacher session).
  Minting is allowed for classes the teacher can view (`microbit_classes` view rule), and command
  keys need the update rule. Bitrelay's rules scope both to school members.
- Limits: 240 requests a minute and 4 streams per key.
