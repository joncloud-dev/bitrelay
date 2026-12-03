/// <reference path="../../../pb_data/types.d.ts" />

migrate(
  (app) => {
    const users = app.findCollectionByNameOrId("_pb_users_auth_");

    app.save(
      new Collection({
        type: "base",
        name: "schools",
        fields: [
          { name: "name", type: "text", required: true, max: 200 },
          { name: "plan", type: "select", maxSelect: 1, values: ["free", "managed"] },
          { name: "max_classes", type: "number", min: 0, onlyInt: true },
          { name: "max_devices", type: "number", min: 0, onlyInt: true },
          { name: "created", type: "autodate", onCreate: true },
          { name: "updated", type: "autodate", onCreate: true, onUpdate: true },
        ],
      })
    );

    const schools = app.findCollectionByNameOrId("schools");

    app.save(
      new Collection({
        type: "base",
        name: "memberships",
        fields: [
          { name: "user", type: "relation", required: true, maxSelect: 1, collectionId: users.id, cascadeDelete: true },
          { name: "school", type: "relation", required: true, maxSelect: 1, collectionId: schools.id, cascadeDelete: true },
          {
            name: "role",
            type: "select",
            required: true,
            maxSelect: 1,
            values: ["admin", "teacher"],
          },
          { name: "created", type: "autodate", onCreate: true },
          { name: "updated", type: "autodate", onCreate: true, onUpdate: true },
        ],
        indexes: [
          "CREATE UNIQUE INDEX idx_memberships_user_school ON memberships (user, school)",
        ],
      })
    );

    const devices = app.findCollectionByNameOrId("devices");

    app.save(
      new Collection({
        type: "base",
        name: "gateways",
        fields: [
          // school is empty while a provisioned gateway awaits claiming by a school admin.
          { name: "school", type: "relation", required: false, maxSelect: 1, collectionId: schools.id },
          { name: "device", type: "relation", required: true, maxSelect: 1, collectionId: devices.id, cascadeDelete: true },
          { name: "label", type: "text", max: 128 },
          { name: "claim_code_hash", type: "text", max: 128, hidden: true },
          { name: "created", type: "autodate", onCreate: true },
          { name: "updated", type: "autodate", onCreate: true, onUpdate: true },
        ],
        indexes: ["CREATE UNIQUE INDEX idx_gateways_device ON gateways (device)"],
      })
    );

    app.save(
      new Collection({
        type: "base",
        name: "invites",
        fields: [
          { name: "school", type: "relation", required: true, maxSelect: 1, collectionId: schools.id, cascadeDelete: true },
          { name: "email", type: "email", required: false },
          {
            name: "role",
            type: "select",
            required: true,
            maxSelect: 1,
            values: ["admin", "teacher"],
          },
          { name: "token_hash", type: "text", required: true, max: 128, hidden: true },
          { name: "created_by", type: "relation", maxSelect: 1, collectionId: users.id },
          { name: "expires_at", type: "date" },
          { name: "used_at", type: "date" },
          { name: "created", type: "autodate", onCreate: true },
          { name: "updated", type: "autodate", onCreate: true, onUpdate: true },
        ],
        indexes: ["CREATE UNIQUE INDEX idx_invites_token_hash ON invites (token_hash)"],
      })
    );

    const classes = app.findCollectionByNameOrId("microbit_classes");
    if (!classes.fields.getByName("school")) {
      classes.fields.add(
        new RelationField({
          name: "school",
          maxSelect: 1,
          collectionId: schools.id,
        })
      );
      app.save(classes);
    }

    app.save(
      new Collection({
        type: "base",
        name: "bitrelay_settings",
        fields: [
          { name: "key", type: "text", required: true, max: 64 },
          { name: "value", type: "json" },
        ],
        indexes: ["CREATE UNIQUE INDEX idx_bitrelay_settings_key ON bitrelay_settings (key)"],
      })
    );
  },
  (app) => {
    try {
      const classes = app.findCollectionByNameOrId("microbit_classes");
      classes.fields.removeByName("school");
      app.save(classes);
    } catch (_) {}
    for (const name of ["bitrelay_settings", "invites", "gateways", "memberships", "schools"]) {
      try {
        app.delete(app.findCollectionByNameOrId(name));
      } catch (_) {}
    }
  }
);
