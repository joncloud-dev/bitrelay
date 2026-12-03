# Bitrelay classroom micro:bit radio + gateway Zephyr module.
if(CONFIG_APP_MBIT_RADIO)
  zephyr_include_directories(mbit_radio)
  zephyr_library()
  zephyr_library_sources(
    mbit_radio/mbit_packet.c
    mbit_radio/mbit_radio.c
  )
  zephyr_library_sources_ifdef(CONFIG_SHELL mbit_radio/mbit_radio_shell.c)
endif()

if(CONFIG_APP_MBIT_GATEWAY)
  zephyr_include_directories(mbit_gateway mbit_radio)
  zephyr_library_named(bitrelay_gateway)
  zephyr_library_sources(mbit_gateway/mbit_gateway.c)
endif()
