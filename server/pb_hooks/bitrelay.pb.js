/// <reference path="../../../pb_data/types.d.ts" />
//
// Bitrelay multi-tenant classroom add-on hooks.
// Runs on the unmodified iotcore binary via PB_HOOKS_DIR.

onBootstrap((e) => {
  e.next();
  const lib = require(`${__hooks}/bitrelay_lib.js`);
  if (lib.isSingleTenant()) {
    lib.ensureSingleTenantSchool(e.app);
  }
});

// Enforce per-school class plan limits whenever a class is created.
onRecordCreate((e) => {
  const lib = require(`${__hooks}/bitrelay_lib.js`);
  const schoolId = e.record.getString("school");
  if (!schoolId) {
    return e.next();
  }
  let school;
  try {
    school = e.app.findRecordById("schools", schoolId);
  } catch (_) {
    throw new BadRequestError("School not found");
  }
  const lim = lib.schoolLimits(school);
  if (lim.maxClasses > 0 && lib.countSchoolClasses(e.app, schoolId) >= lim.maxClasses) {
    throw new ForbiddenError("Class limit reached for this school");
  }
  return e.next();
}, "microbit_classes");

// Enforce per-school device plan limits when a micro:bit auto-registers.
onRecordCreate((e) => {
  const lib = require(`${__hooks}/bitrelay_lib.js`);
  const classId = e.record.getString("microbit_class");
  if (!classId) {
    return e.next();
  }
  let cls;
  try {
    cls = e.app.findRecordById("microbit_classes", classId);
  } catch (_) {
    return e.next();
  }
  const schoolId = cls.getString("school");
  if (!schoolId) {
    return e.next();
  }
  let school;
  try {
    school = e.app.findRecordById("schools", schoolId);
  } catch (_) {
    return e.next();
  }
  const lim = lib.schoolLimits(school);
  if (lim.maxDevices > 0 && lib.countSchoolDevices(e.app, schoolId) >= lim.maxDevices) {
    throw new ForbiddenError("Device limit reached for this school");
  }
  return e.next();
}, "devices");

// GET /api/bitrelay/config — tells the teacher UI whether this instance is
// single-tenant and whether initial setup (first admin) is still open.
routerAdd("GET", "/api/bitrelay/config", (e) => {
  const lib = require(`${__hooks}/bitrelay_lib.js`);
  const singleTenant = lib.isSingleTenant();
  const hasAdmin = lib.hasAnyMembership(e.app);
  return e.json(200, {
    single_tenant: singleTenant,
    signup_open: !singleTenant || !hasAdmin,
    // The iotcore server offers POST /api/microbit/relay (browser USB bridge).
    bridge: true,
    // The iotcore server offers the class data API (/api/v1, keys via
    // /api/microbit/keys) for teacher-built dashboards.
    class_api: true,
  });
});

// POST /api/bitrelay/signup — create a teacher account and a school (managed
// mode), or claim the default school as the first admin (single-tenant mode).
routerAdd("POST", "/api/bitrelay/signup", (e) => {
  const lib = require(`${__hooks}/bitrelay_lib.js`);
  const body = e.requestInfo().body || {};
  const email = String(body.email || "").trim().toLowerCase();
  const password = String(body.password || "");
  const name = String(body.name || "").trim();
  const schoolName = String(body.school_name || "").trim();

  if (!email || password.length < 8) {
    return e.json(400, { message: "email and password (min 8 chars) are required" });
  }

  const singleTenant = lib.isSingleTenant();
  if (singleTenant && lib.hasAnyMembership(e.app)) {
    return e.json(403, { message: "Self-hosted signup is closed; ask your school admin for an invite." });
  }
  if (!singleTenant && !schoolName) {
    return e.json(400, { message: "school_name is required" });
  }

  let userRec;
  let schoolRec;
  try {
    e.app.runInTransaction((tx) => {
      if (singleTenant && lib.hasAnyMembership(tx)) {
        throw new ForbiddenError("Self-hosted signup is closed; ask your school admin for an invite.");
      }
      const users = tx.findCollectionByNameOrId("_pb_users_auth_");
      userRec = new Record(users);
      userRec.set("email", email);
      userRec.set("password", password);
      if (name) userRec.set("name", name);
      userRec.setVerified(true);
      tx.save(userRec);

      if (singleTenant) {
        schoolRec = lib.ensureSingleTenantSchool(tx);
        if (schoolName && schoolRec) {
          schoolRec.set("name", schoolName);
          tx.save(schoolRec);
        }
      } else {
        const schools = tx.findCollectionByNameOrId("schools");
        schoolRec = new Record(schools);
        schoolRec.set("name", schoolName);
        schoolRec.set("plan", "free");
        schoolRec.set("max_classes", 32);
        schoolRec.set("max_devices", 200);
        tx.save(schoolRec);
      }

      const memberships = tx.findCollectionByNameOrId("memberships");
      const m = new Record(memberships);
      m.set("user", userRec.id);
      m.set("school", schoolRec.id);
      m.set("role", "admin");
      tx.save(m);
    });
  } catch (err) {
    const msg = String(err && err.message ? err.message : err);
    if (msg.indexOf("signup is closed") !== -1) {
      return e.json(403, { message: msg });
    }
    return e.json(400, { message: msg });
  }

  const token = userRec.newAuthToken();
  return e.json(200, {
    token: token,
    user: { id: userRec.id, email: userRec.getString("email"), name: userRec.getString("name") },
    school: { id: schoolRec.id, name: schoolRec.getString("name") },
  });
});

// POST /api/bitrelay/invites — school admin creates a one-time invite code.
routerAdd(
  "POST",
  "/api/bitrelay/invites",
  (e) => {
    const lib = require(`${__hooks}/bitrelay_lib.js`);
    const body = e.requestInfo().body || {};
    const schoolId = String(body.school || "").trim();
    const email = String(body.email || "").trim().toLowerCase();
    const role = body.role === "admin" ? "admin" : "teacher";

    if (!schoolId) {
      return e.json(400, { message: "school is required" });
    }
    if (!e.auth.isSuperuser()) {
      const mem = lib.membershipFor(e.app, e.auth.id, schoolId);
      if (!mem || mem.getString("role") !== "admin") {
        return e.json(403, { message: "School admin required" });
      }
    }

    const code = $security.randomString(24);
    const col = e.app.findCollectionByNameOrId("invites");
    const rec = new Record(col);
    rec.set("school", schoolId);
    if (email) rec.set("email", email);
    rec.set("role", role);
    rec.set("token_hash", lib.hashToken(code));
    if (!e.auth.isSuperuser()) rec.set("created_by", e.auth.id);
    rec.set("expires_at", new Date(Date.now() + 7 * 24 * 3600 * 1000).toISOString());
    e.app.save(rec);

    return e.json(200, {
      id: rec.id,
      invite_code: code,
      school: schoolId,
      role: role,
      email: email,
      expires_at: rec.getString("expires_at"),
    });
  },
  $apis.requireAuth()
);

// POST /api/bitrelay/invites/accept — invited teacher creates an account and
// joins the invite's school.
routerAdd("POST", "/api/bitrelay/invites/accept", (e) => {
  const lib = require(`${__hooks}/bitrelay_lib.js`);
  const body = e.requestInfo().body || {};
  const code = String(body.invite_code || "").trim();
  const email = String(body.email || "").trim().toLowerCase();
  const password = String(body.password || "");
  const name = String(body.name || "").trim();

  if (!code || !email || password.length < 8) {
    return e.json(400, { message: "invite_code, email and password (min 8 chars) are required" });
  }

  let inv;
  try {
    inv = e.app.findFirstRecordByData("invites", "token_hash", lib.hashToken(code));
  } catch (_) {
    return e.json(404, { message: "Invalid invite code" });
  }
  if (inv.getString("used_at")) {
    return e.json(400, { message: "Invite already used" });
  }
  const exp = inv.getString("expires_at");
  if (exp && new Date(exp).getTime() < Date.now()) {
    return e.json(400, { message: "Invite expired" });
  }
  const invEmail = inv.getString("email").toLowerCase();
  if (invEmail && invEmail !== email) {
    return e.json(403, { message: "Invite is restricted to a different email address" });
  }

  let userRec;
  try {
    e.app.runInTransaction((tx) => {
      const fresh = tx.findRecordById("invites", inv.id);
      if (fresh.getString("used_at")) {
        throw new BadRequestError("Invite already used");
      }
      const users = tx.findCollectionByNameOrId("_pb_users_auth_");
      userRec = new Record(users);
      userRec.set("email", email);
      userRec.set("password", password);
      if (name) userRec.set("name", name);
      userRec.setVerified(true);
      tx.save(userRec);

      const memberships = tx.findCollectionByNameOrId("memberships");
      const m = new Record(memberships);
      m.set("user", userRec.id);
      m.set("school", fresh.getString("school"));
      m.set("role", fresh.getString("role") || "teacher");
      tx.save(m);

      fresh.set("used_at", new Date().toISOString());
      tx.save(fresh);
    });
  } catch (err) {
    return e.json(400, { message: String(err && err.message ? err.message : err) });
  }

  return e.json(200, {
    token: userRec.newAuthToken(),
    user: { id: userRec.id, email: userRec.getString("email") },
    school: inv.getString("school"),
    role: inv.getString("role"),
  });
});

// POST /api/bitrelay/commands — queue a shadow downlink command for a micro:bit
// in the caller's school via $iot.publishShadowDesired.
routerAdd(
  "POST",
  "/api/bitrelay/commands",
  (e) => {
    const lib = require(`${__hooks}/bitrelay_lib.js`);
    const body = e.requestInfo().body || {};
    const deviceId = String(body.device || "").trim();
    const name = String(body.name || "").trim();
    const value = body.value;

    if (!deviceId || !name || value === undefined || value === null) {
      return e.json(400, { message: "device, name and value are required" });
    }
    if (!lib.commandFitsRadio(name, value)) {
      return e.json(400, { message: "command too long for one radio frame: shorten the name or value" });
    }

    let dev;
    try {
      dev = e.app.findRecordById("devices", deviceId);
    } catch (_) {
      return e.json(404, { message: "device not found" });
    }
    const classId = dev.getString("microbit_class");
    if (!classId) {
      return e.json(400, { message: "not a micro:bit device" });
    }

    if (!e.auth.isSuperuser()) {
      let cls;
      try {
        cls = e.app.findRecordById("microbit_classes", classId);
      } catch (_) {
        return e.json(403, { message: "forbidden" });
      }
      const mem = lib.membershipFor(e.app, e.auth.id, cls.getString("school"));
      if (!mem) {
        return e.json(403, { message: "not a member of this device's school" });
      }
    }

    let desired = {};
    try {
      const sh = e.app.findFirstRecordByFilter("device_shadows", "device = {:d}", { d: deviceId });
      const raw = sh.getString("desired");
      if (raw) desired = JSON.parse(raw);
    } catch (_) {}
    desired[name] = value;

    $iot.publishShadowDesired(deviceId, desired);
    return e.json(200, { device: deviceId, name: name, value: value });
  },
  $apis.requireAuth()
);

// POST /api/bitrelay/gateways/provision — superuser (operator) provisions a
// cellular gateway via $iot.provisionDevice and mints a one-time claim code
// that a school admin later redeems with POST /api/bitrelay/claim-gateway.
routerAdd(
  "POST",
  "/api/bitrelay/gateways/provision",
  (e) => {
    const lib = require(`${__hooks}/bitrelay_lib.js`);
    const body = e.requestInfo().body || {};
    const hwId = String(body.hw_id || "").trim();
    const label = String(body.label || "").trim();
    const transport = String(body.transport || "tn").trim();

    const prov = $iot.provisionDevice(hwId, "", transport);
    const dev = e.app.findFirstRecordByData("devices", "hw_id", prov.hw_id);
    const claimCode = $security.randomString(16);

    const gcol = e.app.findCollectionByNameOrId("gateways");
    const gw = new Record(gcol);
    gw.set("device", dev.id);
    if (label) gw.set("label", label);
    gw.set("claim_code_hash", lib.hashToken(claimCode));
    e.app.save(gw);

    return e.json(200, {
      gateway_id: gw.id,
      device_id: dev.id,
      hw_id: prov.hw_id,
      claim_code: claimCode,
      oscore: prov,
    });
  },
  $apis.requireSuperuserAuth()
);

// POST /api/bitrelay/claim-gateway — school admin claims an unclaimed gateway
// by presenting its hw_id and one-time claim_code.
routerAdd(
  "POST",
  "/api/bitrelay/claim-gateway",
  (e) => {
    const lib = require(`${__hooks}/bitrelay_lib.js`);
    const body = e.requestInfo().body || {};
    const hwId = String(body.hw_id || "").trim();
    const code = String(body.claim_code || "").trim();
    const schoolId = String(body.school || "").trim();
    const label = String(body.label || "").trim();

    if (!hwId || !code || !schoolId) {
      return e.json(400, { message: "hw_id, claim_code and school are required" });
    }
    if (!e.auth.isSuperuser()) {
      const mem = lib.membershipFor(e.app, e.auth.id, schoolId);
      if (!mem || mem.getString("role") !== "admin") {
        return e.json(403, { message: "School admin required" });
      }
    }

    let dev;
    try {
      dev = e.app.findFirstRecordByData("devices", "hw_id", hwId);
    } catch (_) {
      return e.json(404, { message: "Gateway not found" });
    }
    let gw;
    try {
      gw = e.app.findFirstRecordByFilter("gateways", "device = {:d}", { d: dev.id });
    } catch (_) {
      return e.json(404, { message: "Gateway is not claimable" });
    }
    if (gw.getString("school")) {
      return e.json(409, { message: "Gateway is already claimed" });
    }
    const storedHash = gw.getString("claim_code_hash");
    if (!storedHash || !$security.equal(storedHash, lib.hashToken(code))) {
      return e.json(403, { message: "Invalid claim code" });
    }

    gw.set("school", schoolId);
    gw.set("claim_code_hash", "");
    if (label) gw.set("label", label);
    e.app.save(gw);

    return e.json(200, { id: gw.id, device: dev.id, hw_id: dev.getString("hw_id"), school: schoolId });
  },
  $apis.requireAuth()
);

// GET /api/bitrelay/gateways?school=<id> — returns gateways claimed by the
// school along with safe device metadata (hw_id, last_seen, status), since
// gateway devices themselves are not exposed via the micro:bit devices rule.
routerAdd(
  "GET",
  "/api/bitrelay/gateways",
  (e) => {
    const lib = require(`${__hooks}/bitrelay_lib.js`);
    const schoolId = String(e.request.url.query().get("school") || "").trim();
    if (!schoolId) {
      return e.json(400, { message: "school query param is required" });
    }
    if (!e.auth.isSuperuser()) {
      const mem = lib.membershipFor(e.app, e.auth.id, schoolId);
      if (!mem) {
        return e.json(403, { message: "Not a member of this school" });
      }
    }
    const rows = e.app.findRecordsByFilter("gateways", "school = {:s}", "label", 0, 0, {
      s: schoolId,
    });
    const out = [];
    for (const gw of rows) {
      let hwId = "";
      let lastSeen = "";
      let status = "";
      try {
        const dev = e.app.findRecordById("devices", gw.getString("device"));
        hwId = dev.getString("hw_id");
        lastSeen = dev.getString("last_seen");
        status = dev.getString("status");
      } catch (_) {}
      out.push({
        id: gw.id,
        device: gw.getString("device"),
        hw_id: hwId,
        label: gw.getString("label"),
        last_seen: lastSeen,
        status: status,
      });
    }
    return e.json(200, { items: out });
  },
  $apis.requireAuth()
);
