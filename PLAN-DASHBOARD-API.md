# PLAN: Class data API for LLM-built dashboards

Let a teacher ask Claude (artifacts) or ChatGPT to "make a dashboard of my class's micro:bits"
and get a working page in a single attempt. Inserted before WebUSB-bridge Phase 4.

One phase per session. Server work is proven with host-side Go tests and `curl` before any UI
or LLM work.

## Constraints that shape the design (checked 2026-12-12)

- **Claude artifacts cannot `fetch` other hosts** (CSP `connect-src` blocks everything but the
  artifact's own files). The only way out is the artifact `mcp` capability: the page calls the
  *viewer's* claude.ai connectors (`claude.use("mcp")` → `watchTool` / `callTool`) using the viewer's
  own credentials. So reaching Claude artifacts **requires a remote MCP server**. A REST API on
  its own does not help there.
- claude.ai custom connectors and ChatGPT connectors (developer mode / Apps SDK) both speak
  **MCP over streamable HTTP** and authenticate with **OAuth 2.1 (PKCE and dynamic client
  registration)** or with no auth at all. A static bearer header is not an option in either UI.
- Pages an LLM writes that run *outside* a sandbox (a saved HTML file, GitHub Pages, ChatGPT
  code hosted anywhere, Google Sites embed, a school LMS page) can use plain REST with CORS and a key.
  To verify in Phase 4: whether ChatGPT canvas or sites previews allow cross-origin `fetch`.
- The data is about children, so keep it minimal. Expose no student names (none are stored: devices are
  micro:bit serials or friendly names), only class-scoped access, keys that can be revoked and expire,
  and read-only access unless the teacher opts in to commands.

So we build **one data model with two transports**: REST (`/api/v1/…`) and MCP (`/mcp`). Both
are thin layers over the same Go query functions, so they cannot drift apart.

## Data model exposed to LLMs (deliberately flat)

Every name an LLM sees reads as plain English and every value is JSON, with no PocketBase filter syntax,
no CBOR keys and no record expansion.

```
class    { id, name, device_count, online_count }
device   { id, name, online, last_seen, via: "gateway"|"usb_bridge"|null,
           latest: { "<reading name>": { value, ts } }, reported: {…}, desired: {…} }
reading  { device, name, value, ts }          # long format: easiest to chart and filter
```

- `name` on a device = micro:bit friendly name (the 5-letter name derived from the serial,
  e.g. "zuvip", what students see in MakeCode), falling back to `hw_id`. Optional teacher label later.
- `online` = seen within 2 min (constant documented in the API).
- `ts` = RFC 3339 UTC strings everywhere; `since` accepts RFC 3339 or a relative `15m`/`2h`/`7d`.

## Auth: class keys

New core collection `api_keys`: `key_hash` (sha256, hidden), `prefix` (first 8 chars, shown),
`label`, `owner` (→ users), `classes` (→ microbit_classes, multi), `scopes` (`read`, `command`),
`expires_at`, `last_used_at`, `revoked_at`. Key format `brk_<32 base62>`.

- Mint or revoke: `POST/DELETE /api/microbit/keys` (teacher session). Minting is allowed for a class
  the user owns or passes the `microbit_classes` **view rule** for; command keys need the **update
  rule**. (Built: this replaced the planned `MICROBIT_CLASS_ACCESS_RULE` env. Bitrelay's existing
  school-member class rules apply with no extra config.) The check is repeated on every request, so
  a key stops working for a teacher who leaves the school. Default expiry is 90 days, maximum 1 year.
- REST: `Authorization: Bearer brk_…`, or `?key=brk_…` (EventSource cannot set headers).
  CORS `*` with no credentials (no cookies are involved, so this is safe).
- Per-key rate limit (e.g. 120 req/min, plus SSE connections ≤ 4 per key). A 429 includes `Retry-After`.
- OAuth access tokens (Phase 3) are rows in the same table, so a single revoke list covers every
  client.

## REST surface (`/api/v1`, core)

| Method | Path | Notes |
|---|---|---|
| GET | `/api/v1` | index: who am I (key label, classes, scopes), links to everything below |
| GET | `/api/v1/classes` | classes the key covers |
| GET | `/api/v1/devices?class=` | devices with `latest`, `online`, shadow |
| GET | `/api/v1/readings?class=&device=&name=&since=&until=&limit=` | long format, newest last, `limit` ≤ 5000, `next` cursor |
| GET | `/api/v1/readings.csv?…` | same, CSV (spreadsheets, pandas) |
| GET | `/api/v1/stream?class=` | SSE: `reading`, `device` (online/offline), `shadow` events |
| POST | `/api/v1/devices/{id}/commands` | `{name, value}` → shadow desired; needs `command` scope; same 28-byte radio budget check as `/api/bitrelay/commands` (moved to core) |
| GET | `/api/v1/openapi.json` | OpenAPI 3.1 with descriptions and examples on every field |
| GET | `/llms.txt` | plain-text guide for LLMs: auth, every endpoint, 3 copy-paste JS snippets (fetch latest, poll chart, SSE), limits, error format |

Errors always use `{"error":{"code":"…","message":"…","hint":"…"}}`. The `hint` says what to change
(for example "key lacks the command scope; ask the teacher to create a key with Commands enabled").

## MCP surface (`/mcp`, core)

Streamable HTTP, official Go SDK (`github.com/modelcontextprotocol/go-sdk`), stateless.
The tools mirror REST exactly and each has a JSON-schema output:

- `list_classes()`, `list_devices(class)`, `get_readings(class?, device?, name?, since?, limit?)`,
  `send_command(device, name, value)` (only listed when the token has the `command` scope).
- Tool descriptions say how to use them from an artifact, for example "poll `list_devices` every 5–10 s
  with watchTool refetchInterval; readings are long format".
- OAuth 2.1 authorization server in core: `/.well-known/oauth-protected-resource`,
  `/.well-known/oauth-authorization-server`, `/oauth/register` (DCR), `/oauth/authorize` (a page
  served by the add-on: teacher logs in with the existing session, ticks classes and the
  Commands box, then approves), `/oauth/token` (code + PKCE S256, refresh). The issued token is an
  `api_keys` row (`source: oauth`, client name).

## Phases

### Phase 1 — Core: keys + REST v1 + LLM docs

**Status 2026-12-12: DONE locally (not released). Core `internal/platform/classdata` + migration
`1718000036_api_keys`; 11 unit tests (`classdata_test.go`, -race clean) + live E2E step 10 in
`microbitclassapi/bitrelay_e2e_test.go` (school-scoped mint, `via=usb_bridge`, commands, CORS
preflight, llms.txt); full `go test ./...` green. Deviations: class access via collection rules
instead of an env (above); the `/api/bitrelay/commands` budget check is duplicated in Go rather than
moved; llms.txt at `/api/v1/llms.txt` (not the site root, which belongs to the add-on's pb_public);
device lookup also accepts the 5-letter friendly name / hw_id; readings paging is by telemetry row,
so a page can run a few readings past `limit`. Gate: `dashboard.html` (Phase 2 starter) charted
history + live SSE against a local server fed with simulated telemetry. Released core
60577b8 → `v0.1.0-preview.20`.**

1. Migration `api_keys`; mint, list and revoke endpoints; `MICROBIT_CLASS_ACCESS_RULE`.
2. Package `internal/platform/classdata`: query functions (classes, devices with latest + online +
   via, readings long format with cursor) and the REST handlers, CORS, error envelope, per-key rate limit.
3. SSE `/api/v1/stream`: hook telemetry/shadow record-after-create/update and fan out to subscribers
   filtered by the key's classes.
4. Move the command budget check from bitrelay JS to core; `POST …/commands`.
5. `openapi.json` + `llms.txt` generated from one Go description table (single source of truth).
6. Tests: key scoping (a key for class A cannot see B: 404, not 403), expired and revoked keys → 401,
   `command` scope enforced, CORS preflight, cursor paging, SSE receives a reading inserted by the
   simulated micro:bit path (`mustMicrobitClient`), and `llms.txt` examples parse.
7. Release `v0.1.0-preview.20`.

**Gate:** Go tests green; with a key against a local server, `curl /api/v1/devices` and
`/api/v1/readings?since=1h` return the simulated class; a hand-written 30-line HTML page opened
from `file://` charts live readings via SSE.

### Phase 2 — Bitrelay: teacher UI + prompt kit, deploy

**Status 2026-12-12: built, checked in Chrome against a local server (key create/list, prompt
copy, starter dashboard live), deployed to bitrelay.fly.dev (bitrelay 8731bb4, iotcore preview.20;
smoke: llms.txt, 401s, CORS, `class_api: true`). LLM gate (real Claude/ChatGPT output) pending.**
`pb_public/dashboard.js` card ("Build your own dashboard", shown when config `class_api: true`),
`pb_public/dashboard.html` starter page, Name column (5-letter friendly name) in the class table,
`docs/dashboards.md`. The copied prompt embeds the full llms.txt and **never contains the key**: the
generated page asks for it in an input field (keys stay out of chat histories). No Dockerfile change
needed (no new env). Friendly-name algorithm still to be checked against a real micro:bit's
MakeCode name.

1. `MICROBIT_CLASS_ACCESS_RULE` = member of the class's school (Dockerfile + compose).
2. New "Build your own dashboard" card in `index.html`: create a key (class picker, Commands
   checkbox, expiry), show it once, list and revoke keys (prefix, label, last used).
3. A **Copy prompt for Claude / ChatGPT** button that produces a ready-to-paste prompt:
   API base URL, key, link to `llms.txt`, the class's reading names seen so far, and a suggested
   ask ("a big-number tile per student plus a live temperature chart, projector friendly").
4. `docs/dashboards.md`: three ways (connector in Claude, connector in ChatGPT, standalone HTML
   with a key), privacy note (anyone holding a key or a shared page can read the class data, so revoke
   after the lesson), example prompts.
5. Deploy to bitrelay.fly.dev with core preview.20.

**Gate:** paste the generated prompt into Claude and ChatGPT and save the HTML they produce.
Opened as a local file, it shows the real class on bitrelay.fly.dev without hand edits.

### Phase 3 — Core: MCP server + OAuth

1. `/mcp` with the four tools on top of `classdata`.
2. OAuth 2.1 endpoints above; consent page in bitrelay `pb_public/oauth.html` (reuses `auth.js`).
3. Tests: full OAuth code + PKCE flow in Go, DCR, token → MCP `tools/list` / `tools/call`,
   revoke → 401, scope hides `send_command`.
4. Release and deploy.

**Gate:** bitrelay.fly.dev added as a custom connector in claude.ai; asking Claude for "a live
dashboard of my class" yields an artifact (with the `mcp` capability) that shows the real
micro:bits updating. The same connector works in ChatGPT developer mode for chat questions
("which micro:bit is warmest?").

### Phase 4 — Polish from real use

1. Run 3 teacher-style prompts per platform and fix what LLMs got wrong (field names, docs gaps).
2. Verify ChatGPT canvas/sites network rules; document what works.
3. Optional: teacher-set device labels; `get_class_summary` tool (min/max/mean per reading)
   if LLMs keep recomputing it.

## Open questions

- Could an authless MCP URL that carries the key (`/mcp/k/brk_…`) ship in Phase 2 as a stopgap
  before OAuth? It works in both connector UIs today, but the key ends up in proxy logs and in
  connector settings.
- Should students (not only teachers) ever get read keys, for example to build their own class's dashboard
  in a lesson? That would need a "class read key" minted by the teacher without a user account.
