bitrelay.start("PASTE_CLASS_CODE_HERE")
basic.showIcon(IconNames.Square)

bitrelay.onCommand(function (name, value) {
    if (name == "led") {
        if (value) {
            led.plot(0, 0)
        } else {
            led.unplot(0, 0)
        }
    }
})

bitrelay.onText(function (name, text) {
    if (name == "msg") basic.showString(text)
})

loops.everyInterval(20000, function () {
    bitrelay.sendValue("temp", input.temperature())
    led.toggle(4, 4)
})

loops.everyInterval(5000, function () {
    if (bitrelay.connected()) {
        basic.showIcon(IconNames.Heart)
    } else {
        basic.showIcon(IconNames.Square)
    }
})
