/**
 * Bitrelay blocks — micro:bit V2 only (OSCORE in C++).
 * Frames go out as raw radio packets to an nRF91 classroom gateway.
 */

//% weight=95 color="#0c6c99" icon="\uf1eb"
//% groups=['Setup', 'Send', 'Receive', 'Bridge']
namespace bitrelay {
    const CONNECTED_MS = 120000
    let lastAck = -CONNECTED_MS
    let numberHandler: (name: string, value: number) => void
    let textHandler: (name: string, text: string) => void

    //% blockId=bitrelay_start block="bitrelay start class $classCode||group $group"
    //% group.min=0 group.max=255 group.defl=0
    //% group="Setup"
    export function start(classCode: string, group?: number): void {
        radio.setGroup(group || 0)
        radio.setFrequencyBand(7)
        radio.setTransmitPower(7)
        if (!_init(classCode)) {
            basic.showIcon(IconNames.No)
            return
        }
        radio.onDataReceived(receive)
    }

    function receive(): void {
        const raw = radio.readRawPacket()
        if (!raw || !_downlink(raw)) return
        lastAck = control.millis()

        const names: string[] = []
        const texts: string[] = []
        const numbers: number[] = []
        for (let i = 0; i < _commandCount(); i++) {
            names.push(_commandName(i))
            texts.push(_commandIsText(i) ? _commandText(i) : null)
            numbers.push(_commandNumber(i))
        }
        const ack = _ack()
        if (ack.length > 0) radio.sendRawPacket(ack)

        for (let i = 0; i < names.length; i++) {
            if (texts[i] != null) {
                if (textHandler) textHandler(names[i], texts[i])
            } else if (numberHandler) {
                numberHandler(names[i], numbers[i])
            }
        }
    }

    //% blockId=bitrelay_send_value block="bitrelay send $name = $value"
    //% name.defl="temp"
    //% group="Send"
    export function sendValue(name: string, value: number): void {
        const frame = _uplink(name, value)
        if (frame.length > 0) radio.sendRawPacket(frame)
    }

    //% blockId=bitrelay_connected block="bitrelay connected?"
    //% group="Send"
    export function connected(): boolean {
        return control.millis() - lastAck < CONNECTED_MS
    }

    //% blockId=bitrelay_on_command block="on bitrelay command $name $value"
    //% draggableParameters="reporter"
    //% group="Receive"
    export function onCommand(handler: (name: string, value: number) => void): void {
        numberHandler = handler
    }

    //% blockId=bitrelay_on_text block="on bitrelay text $name $text"
    //% draggableParameters="reporter"
    //% group="Receive"
    export function onText(handler: (name: string, text: string) => void): void {
        textHandler = handler
    }

    //% shim=bitrelay::_init
    function _init(classCode: string): boolean { return true }

    //% shim=bitrelay::_uplink
    function _uplink(name: string, value: number): Buffer { return control.createBuffer(0) }

    //% shim=bitrelay::_downlink
    function _downlink(raw: Buffer): boolean { return false }

    //% shim=bitrelay::_ack
    function _ack(): Buffer { return control.createBuffer(0) }

    //% shim=bitrelay::_commandCount
    function _commandCount(): number { return 0 }

    //% shim=bitrelay::_commandName
    function _commandName(i: number): string { return "" }

    //% shim=bitrelay::_commandIsText
    function _commandIsText(i: number): boolean { return false }

    //% shim=bitrelay::_commandNumber
    function _commandNumber(i: number): number { return 0 }

    //% shim=bitrelay::_commandText
    function _commandText(i: number): string { return "" }
}