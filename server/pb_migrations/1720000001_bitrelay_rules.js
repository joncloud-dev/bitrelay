/// <reference path="../../../pb_data/types.d.ts" />

// Tenant-scoped PocketBase API rules for Bitrelay.
// Uses "?=" (any-match) on a single @collection.memberships alias so SQL joins
// one memberships row and evaluates school, user, and role against that same row.

migrate(
  (app) => {
    const memberOfSchool =
      '@request.auth.id != "" && @collection.memberships.school ?= id && @collection.memberships.user ?= @request.auth.id';
    const adminOfSchool =
      '@request.auth.id != "" && @collection.memberships.school ?= id && @collection.memberships.user ?= @request.auth.id && @collection.memberships.role ?= "admin"';

    const schools = app.findCollectionByNameOrId("schools");
    schools.listRule = memberOfSchool;
    schools.viewRule = memberOfSchool;
    schools.createRule = null; // created via /api/bitrelay/signup or bootstrap
    schools.updateRule = adminOfSchool;
    schools.deleteRule = null;
    app.save(schools);

    const memberships = app.findCollectionByNameOrId("memberships");
    const membershipView =
      '@request.auth.id != "" && (user = @request.auth.id || (@collection.memberships:my.school ?= school && @collection.memberships:my.user ?= @request.auth.id && @collection.memberships:my.role ?= "admin"))';
    memberships.listRule = membershipView;
    memberships.viewRule = membershipView;
    memberships.createRule = null;
    memberships.updateRule = null;
    memberships.deleteRule = null;
    app.save(memberships);

    const gateways = app.findCollectionByNameOrId("gateways");
    gateways.listRule =
      '@request.auth.id != "" && school != "" && @collection.memberships.school ?= school && @collection.memberships.user ?= @request.auth.id';
    gateways.viewRule = gateways.listRule;
    gateways.createRule = null;
    gateways.updateRule =
      '@request.auth.id != "" && school != "" && @collection.memberships.school ?= school && @collection.memberships.user ?= @request.auth.id && @collection.memberships.role ?= "admin"';
    gateways.deleteRule = null;
    app.save(gateways);

    const invites = app.findCollectionByNameOrId("invites");
    invites.listRule =
      '@request.auth.id != "" && @collection.memberships.school ?= school && @collection.memberships.user ?= @request.auth.id && @collection.memberships.role ?= "admin"';
    invites.viewRule = invites.listRule;
    invites.createRule = null;
    invites.updateRule = null;
    invites.deleteRule = null;
    app.save(invites);

    const classMemberRule =
      '@request.auth.id != "" && school != "" && @collection.memberships.school ?= school && @collection.memberships.user ?= @request.auth.id';
    const classAdminRule =
      '@request.auth.id != "" && school != "" && @collection.memberships.school ?= school && @collection.memberships.user ?= @request.auth.id && @collection.memberships.role ?= "admin"';

    const classes = app.findCollectionByNameOrId("microbit_classes");
    classes.listRule = classMemberRule;
    classes.viewRule = classMemberRule;
    classes.createRule = classMemberRule;
    classes.updateRule = classMemberRule;
    classes.deleteRule = classAdminRule;
    app.save(classes);

    const devices = app.findCollectionByNameOrId("devices");
    devices.listRule =
      '@request.auth.id != "" && microbit_class != "" && microbit_class.school != "" && @collection.memberships.school ?= microbit_class.school && @collection.memberships.user ?= @request.auth.id';
    devices.viewRule = devices.listRule;
    devices.createRule = null;
    devices.updateRule = null;
    devices.deleteRule = null;
    app.save(devices);

    const telemetry = app.findCollectionByNameOrId("telemetry");
    const telRule =
      '@request.auth.id != "" && device.microbit_class != "" && device.microbit_class.school != "" && @collection.memberships.school ?= device.microbit_class.school && @collection.memberships.user ?= @request.auth.id';
    telemetry.listRule = telRule;
    telemetry.viewRule = telRule;
    telemetry.createRule = null;
    telemetry.updateRule = null;
    telemetry.deleteRule = null;
    app.save(telemetry);

    const shadows = app.findCollectionByNameOrId("device_shadows");
    shadows.listRule = telRule;
    shadows.viewRule = telRule;
    // Commands go through POST /api/bitrelay/commands ($iot.publishShadowDesired).
    shadows.createRule = null;
    shadows.updateRule = null;
    shadows.deleteRule = null;
    app.save(shadows);

    // Lock direct user self-registration so signup always flows through
    // /api/bitrelay/signup (which enforces single-tenant lock) or invites.
    const users = app.findCollectionByNameOrId("_pb_users_auth_");
    users.createRule = null;
    app.save(users);
  },
  (app) => {
    for (const name of [
      "schools",
      "memberships",
      "gateways",
      "invites",
      "microbit_classes",
      "devices",
      "telemetry",
      "device_shadows",
    ]) {
      try {
        const c = app.findCollectionByNameOrId(name);
        c.listRule = null;
        c.viewRule = null;
        c.createRule = null;
        c.updateRule = null;
        c.deleteRule = null;
        app.save(c);
      } catch (_) {}
    }
    try {
      const users = app.findCollectionByNameOrId("_pb_users_auth_");
      users.createRule = "";
      app.save(users);
    } catch (_) {}
  }
);
