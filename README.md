# theBox firmware

Firmware and release files for the theBox desk clock (ESP32-2432S028R "CYD").

- `clock_dashboard/` the sketch
- `tft/User_Setup.h` display settings, copied into the TFT_eSPI library when building
- `release_note.txt` first line shows on the clock's update screen (45 characters max)

To release: raise FW_BUILD and FW_VERSION in the sketch, edit release_note.txt, commit, then push a tag (for example v1.5).
