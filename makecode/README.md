# MakeCode projects

The Bitrelay MakeCode extension lives in its own repository,
[joncloud-dev/pxt-bitrelay](https://github.com/joncloud-dev/pxt-bitrelay), because the MakeCode
editor loads extensions from a repository root. In the editor: **Extensions** → paste
`https://github.com/joncloud-dev/pxt-bitrelay`.

This folder holds projects that use it, pinned to a release tag in their `pxt.json`
(`github:joncloud-dev/pxt-bitrelay#v0.2.0`):

- `example/`: a student micro:bit sending readings.
- `bridge/`: the USB bridge program; its V2 build is served as
  `server/pb_public/bitrelay-bridge.hex`.

Build locally (fetches the extension from GitHub, C++ compiled by the MakeCode cloud):

```bash
cd makecode/bridge
npx makecode@1.3.6 build
cp built/mbcodal-binary.hex ../../server/pb_public/bitrelay-bridge.hex
```

To develop the extension and a project together, check out pxt-bitrelay next to this repo and add
an `mkc.json` with `{"links": {"bitrelay": "../../../pxt-bitrelay"}}` to the project (do not commit
it).

After a new extension release, bump the tag in both `pxt.json` files and rebuild the bridge hex.
