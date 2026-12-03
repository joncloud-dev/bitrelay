# joncloud-core (portable C)

OSCORE protect/unprotect and compact `'J'`/`'K'` radio frames for BBC micro:bit V2.
Shared by the MakeCode `joncloud` extension and host tests cross-checked against the
Go server (`iotcore/internal/oscore`).

## Host test

```bash
make test
```

From the Go tree (the Go server decrypts C uplinks and C verifies Go downlinks):

```bash
go test ./internal/platform/microbit/ -run Joncloud
```

`make pxt` copies the sources into `../pxt-joncloud/libs/joncloud` as `.cpp` files.

## Algorithms

- HKDF-SHA256 (RFC 8613 §3.2.1)
- AES-CCM-16-64-128 (COSE alg 10)
- Software AES-128 on the host; the MakeCode port may use the nRF52833 ECB peripheral later.