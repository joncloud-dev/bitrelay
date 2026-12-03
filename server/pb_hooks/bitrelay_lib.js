/// <reference path="../../../pb_data/types.d.ts" />
//
// Shared helpers for bitrelay.pb.js. Each PocketBase JSVM handler executes in
// its own isolated VM from the pool, so handlers require() this module rather
// than closing over top-level declarations.

const DEFAULT_MAX_CLASSES = 32;
const DEFAULT_MAX_DEVICES = 200;
const CMD_BUDGET = 28; // matches K-frame payload budget for one shadow delta entry

function isSingleTenant() {
  return $os.getenv("BITRELAY_SINGLE_TENANT") === "1";
}

function hashToken(code) {
  return $security.sha256(String(code || ""));
}

function jsonSetting(app, key) {
  try {
    const rec = app.findFirstRecordByData("bitrelay_settings", "key", key);
    const raw = rec.getString("value");
    return raw ? JSON.parse(raw) : null;
  } catch (_) {
    return null;
  }
}

function ensureSingleTenantSchool(app) {
  try {
    app.findCollectionByNameOrId("bitrelay_settings");
    app.findCollectionByNameOrId("schools");
  } catch (_) {
    return null;
  }
  const existing = jsonSetting(app, "single_tenant_ready");
  if (existing && existing.schoolId) {
    try {
      return app.findRecordById("schools", existing.schoolId);
    } catch (_) {}
  }
  const schools = app.findCollectionByNameOrId("schools");
  const rec = new Record(schools);
  rec.set("name", $os.getenv("BITRELAY_SCHOOL_NAME") || "My school");
  rec.set("plan", "free");
  rec.set("max_classes", 64);
  rec.set("max_devices", 500);
  app.save(rec);

  const settings = app.findCollectionByNameOrId("bitrelay_settings");
  let flag;
  try {
    flag = app.findFirstRecordByData("bitrelay_settings", "key", "single_tenant_ready");
  } catch (_) {
    flag = new Record(settings);
    flag.set("key", "single_tenant_ready");
  }
  flag.set("value", { schoolId: rec.id });
  app.save(flag);
  return rec;
}

function hasAnyMembership(app) {
  try {
    const rows = app.findRecordsByFilter("memberships", 'id != ""', "", 1, 0);
    return rows.length > 0;
  } catch (_) {
    return false;
  }
}

function membershipFor(app, userId, schoolId) {
  if (!userId || !schoolId) return null;
  try {
    return app.findFirstRecordByFilter(
      "memberships",
      "user = {:u} && school = {:s}",
      { u: userId, s: schoolId }
    );
  } catch (_) {
    return null;
  }
}

function userMemberships(app, userId) {
  if (!userId) return [];
  try {
    return app.findRecordsByFilter("memberships", "user = {:u}", "", 0, 0, { u: userId });
  } catch (_) {
    return [];
  }
}

function schoolLimits(school) {
  return {
    maxClasses: school.getInt("max_classes") || DEFAULT_MAX_CLASSES,
    maxDevices: school.getInt("max_devices") || DEFAULT_MAX_DEVICES,
  };
}

function countSchoolClasses(app, schoolId) {
  const rows = app.findRecordsByFilter("microbit_classes", "school = {:s}", "", 0, 0, {
    s: schoolId,
  });
  return rows.length;
}

function countSchoolDevices(app, schoolId) {
  const rows = app.findRecordsByFilter(
    "devices",
    "microbit_class.school = {:s}",
    "",
    0,
    0,
    { s: schoolId }
  );
  return rows.length;
}

function cborUtf8Len(str) {
  let bytes = 0;
  for (let i = 0; i < str.length; i++) {
    const c = str.charCodeAt(i);
    if (c < 0x80) bytes += 1;
    else if (c < 0x800) bytes += 2;
    else if (c >= 0xd800 && c <= 0xdbff) {
      bytes += 4;
      i++;
    } else bytes += 3;
  }
  return bytes;
}

function cborValueSize(v) {
  if (typeof v === "boolean") return 1;
  if (typeof v === "string") {
    const len = cborUtf8Len(v);
    return (len < 24 ? 1 : 2) + len;
  }
  if (typeof v !== "number" || !Number.isFinite(v)) return 999;
  if (!Number.isInteger(v)) return 9;
  const n = v < 0 ? -1 - v : v;
  return n < 24 ? 1 : n < 256 ? 2 : n < 65536 ? 3 : 5;
}

function commandFitsRadio(name, value) {
  const nameBytes = cborUtf8Len(name);
  if (nameBytes === 0 || nameBytes > 15) return false;
  return 1 + nameBytes + cborValueSize(value) <= CMD_BUDGET;
}

module.exports = {
  isSingleTenant,
  hashToken,
  jsonSetting,
  ensureSingleTenantSchool,
  hasAnyMembership,
  membershipFor,
  userMemberships,
  schoolLimits,
  countSchoolClasses,
  countSchoolDevices,
  commandFitsRadio,
};
