# MakeCode extension

The classroom extension lives in `libs/bitrelay/`.

MakeCode loads GitHub extensions from the **repository root** (not a subdirectory):

1. Publish `libs/bitrelay/` as its own `pxt-bitrelay` repository (recommended for MakeCode import).
2. Local compile (simulator/CI check, no hardware):

```bash
cd e2e-local
npx makecode@1.3.6 build
```
