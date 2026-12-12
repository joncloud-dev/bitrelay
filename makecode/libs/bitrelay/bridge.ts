/**
 * USB bridge: relays student 'J' radio frames to a host (web page or script)
 * over USB serial and transmits the 'K' replies it writes back. Frames are
 * end-to-end OSCORE between each student micro:bit and the server, so the
 * bridge holds no keys and never touches the crypto.
 *
 * Line protocol (115200 8N1, one '\n'-terminated ASCII line per message):
 *   bridge -> host:  "J <hex frame> <rssi>"   a received 'J' frame
 *                    "I <version> <group>"    on start, after G, and on "?"
 *   host -> bridge:  "K <hex frame>"          transmit a 'K' frame
 *                    "G <0..255>"             set the radio group
 *                    "?"                      report "I ..."
 * Other lines are ignored.
 */
namespace bitrelay {
    const BRIDGE_VERSION = 1
    let bridgeGroup = 0
    let bridging = false

    /**
     * Turn this micro:bit into a USB bridge for the class: plug it into the
     * teacher's computer or phone and open the Bitrelay page (or run the host
     * script). Do not combine with "bitrelay start".
     */
    //% blockId=bitrelay_bridge block="bitrelay bridge||group $group"
    //% group.min=0 group.max=255 group.defl=0
    //% group="Bridge" weight=10
    export function bridge(group?: number): void {
        if (bridging) return
        bridging = true
        bridgeGroup = (group || 0) & 0xff

        serial.redirectToUSB()
        serial.setBaudRate(BaudRate.BaudRate115200)
        serial.setRxBufferSize(200)
        serial.setTxBufferSize(200)

        radio.setGroup(bridgeGroup)
        radio.setFrequencyBand(7)
        radio.setTransmitPower(7)
        control.onEvent(DAL.MICROBIT_ID_RADIO, DAL.MICROBIT_RADIO_EVT_DATAGRAM, bridgeDrain)
        serial.onDataReceived(serial.delimiters(Delimiters.NewLine), bridgeLine)

        basic.showLeds(`
            . . . . .
            . # . # .
            # # # # #
            . # . # .
            . . . . .
            `, 0)
        bridgeInfo()
        bridgeDrain()
    }

    function bridgeInfo(): void {
        serial.writeLine("I " + BRIDGE_VERSION + " " + bridgeGroup)
    }

    function bridgeDrain(): void {
        while (true) {
            const f = _bridgeRead()
            if (f.length == 0) return
            if (f[0] != 0x4a) continue // only student 'J' frames
            serial.writeLine("J " + f.toHex() + " " + _bridgeRssi())
            led.toggle(0, 0)
        }
    }

    function bridgeLine(): void {
        const line = serial.readUntil(serial.delimiters(Delimiters.NewLine)).trim()
        if (line.length == 0) return
        const cmd = line.charAt(0)
        const arg = line.substr(1).trim()
        if (cmd == "K") {
            const f = hexToBuffer(arg)
            if (f && f[0] == 0x4b) {
                _bridgeSend(f)
                led.toggle(4, 0)
            }
        } else if (cmd == "G") {
            const g = parseInt(arg)
            if (g >= 0 && g <= 255 && arg.length > 0) {
                bridgeGroup = g
                radio.setGroup(g)
            }
            bridgeInfo()
        } else if (cmd == "?") {
            bridgeInfo()
        }
    }

    function nibble(c: number): number {
        if (c >= 48 && c <= 57) return c - 48
        if (c >= 97 && c <= 102) return c - 87
        if (c >= 65 && c <= 70) return c - 55
        return -1
    }

    /** Decodes a 1..61-byte hex string (a CODAL datagram at most), or returns null. */
    function hexToBuffer(h: string): Buffer {
        const n = h.length >> 1
        if (n == 0 || n > 61 || (h.length & 1)) return null
        const b = control.createBuffer(n)
        for (let i = 0; i < n; i++) {
            const hi = nibble(h.charCodeAt(2 * i))
            const lo = nibble(h.charCodeAt(2 * i + 1))
            if (hi < 0 || lo < 0) return null
            b[i] = (hi << 4) | lo
        }
        return b
    }

    //% shim=bitrelay::_bridgeRead
    function _bridgeRead(): Buffer { return control.createBuffer(0) }

    //% shim=bitrelay::_bridgeRssi
    function _bridgeRssi(): number { return 0 }

    //% shim=bitrelay::_bridgeSend
    function _bridgeSend(buf: Buffer): void { }
}
