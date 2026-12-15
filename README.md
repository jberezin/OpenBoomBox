# OpenBoombox

![OpenBoombox: fully open source ESP32 Bluetooth and multiroom audio](social-preview.png)

OpenBoombox is an **open-source project in progress** to create a customizable ESP32-powered boombox. It brings together hardware selection, enclosure designs, and our own firmware, built on the widely used audio libraries by [Phil Schatzmann](https://github.com/pschatzmann) and contributors.

The images below are mockups of a modular three-piece design with detachable speaker pods and a central electronics unit.

![Modular wooden boombox with detachable speaker pods and a central control unit](image_8ea19267%20%281%29.jpg)

## Project overview

- **Hardware options:** An ESP32 development board paired with an amplifier, or an AI-Thinker ESP32-A1S AudioKit. The proposed modular build uses an AudioKit, a TPA3116D2 stereo amplifier, and two JVC CS-J520X speakers.
- **Modular enclosure:** A central electronics unit and two detachable speaker pods, joined with latches, alignment dowels, and magnetic connectors.
- **Fabrication:** Parametric OpenSCAD designs for a full-CNC build, a hybrid CNC/router build, and a rear wire-pocket insert.
- **Power:** The proposed parts list includes a 4S lithium-ion battery, charging components, and a 5 V converter for the AudioKit.
- **Beginner-friendly Bluetooth:** Our PlatformIO firmware currently targets the ES8388 AudioKit and provides a Bluetooth A2DP audio sink named **OpenBoombox** and AudioKit LINE IN playback.
- **Wi-Fi multiroom option:** Compatible hardware can run Squeezelite-ESP32 with Lyrion Music Server for synchronized audio across rooms, similar to a Sonos setup. This option involves more technical setup.

![Front view of the modular boombox design](image_c4bf55b7%20%281%29.jpg)

The images illustrate the enclosure concept; check the actual component dimensions and design files before fabrication.

## Hardware and enclosure

The hardware can be based on a general ESP32 development board with a suitable audio output and amplifier, or on an AI-Thinker ESP32-A1S AudioKit. The checked-in firmware is configured specifically for the ES8388 AudioKit; a general ESP32 board requires firmware and wiring changes for its audio hardware.

Start with the [bill of materials](BOM_checklist.csv) and [project PDF](BoomBox.pdf). The BOM specifies 12 mm plywood or MDF, 5.25-inch speakers, an AudioKit, an amplifier, and the proposed power and connector hardware.

The main enclosure files are:

| File | Purpose |
| --- | --- |
| [Full-CNC enclosure](modular_boombox_full_cnc%20%281%29.scad) | Three-piece enclosure panels and CNC jig. |
| [Hybrid 3018/router design](boombox_hybrid_3018_dexter%20%281%29.scad) | Templates and parts for a hybrid CNC and router workflow. |
| [Rear wire-pocket insert 1](rear_wire_pocket_insert%20%281%29.scad), [insert 2](rear_wire_pocket_insert%20%282%29.scad) | Rear wire-pocket designs. |

Open the designs in [OpenSCAD](https://openscad.org/), choose a `part` in the customizer or source, and check the parameters against your actual materials and hardware before exporting or cutting. The full-CNC design defaults to 230 mm high and 170 mm deep modules, with 170 mm wide speaker pods and a 140 mm wide center unit.

> **Safety:** Lithium-ion batteries can cause fire or injury if incorrectly assembled, charged, or protected. Use a properly rated 4S battery pack and BMS, fuse the battery, and use a charger suitable for the pack. Verify polarity, voltage, current ratings, insulation, and connector wiring before powering the build. Follow the amplifier manufacturer's wiring instructions; do not assume speaker outputs share a common ground.

## Firmware

Our firmware in [`src/main.cpp`](src/main.cpp) is a beginner-friendly, Bluetooth-based option. It initializes the ES8388 AudioKit for 16-bit stereo input and output, sets its output volume to 75%, and starts a Bluetooth A2DP sink. Pair a phone or other Bluetooth audio source with **OpenBoombox** to stream audio.

Connect a stereo line-level source to the AudioKit's **LINE IN** jack (not the headphone output). Automatic source selection is enabled by default. Bluetooth takes priority while it is playing; otherwise, the boombox selects AUX when it detects audio for half a second. AUX stays muted until then, so short noise bursts are not played. Each time AUX is selected, the detected level is printed to the serial monitor. After three seconds of AUX silence it returns to Bluetooth standby. A connected but paused phone does not block AUX. KEY1 is disabled in automatic mode. AUX monitoring pauses during Bluetooth playback and resumes after a short delay when Bluetooth stops.

For manual selection, set `AUTO_SWITCH` to `0` in [`src/main.cpp`](src/main.cpp) and recompile. Bluetooth is selected on startup; press **KEY1** to toggle between Bluetooth and AUX. Bluetooth stays connected in AUX mode, but its audio is not played or paused automatically.

Automatic AUX detection measures audio level, not whether a cable is plugged in. Very quiet music may not trigger it, while noise may trigger it; short silent passages remain on AUX for three seconds. AUX detection ignores the first second after startup so codec power-up noise does not trigger it. The detection threshold and timing constants are in [`src/source_selector.h`](src/source_selector.h).

The AudioKit's onboard GPIO 22 LED lights when AUX is selected and turns off in Bluetooth mode. It is on the AudioKit board, so it may not be visible when the enclosure is closed.

The AUX path uses `ADC_INPUT_LINE2`, following [Phil Schatzmann's AudioKit input example](https://www.pschatzmann.ch/home/2021/12/15/audiokit-audio-input/). Some ES8388 AudioKit boards mix their onboard microphones into the line input, so ambient sound or feedback may also be audible. Start with low source and amplifier volume. The board's LINE IN jack does not provide automatic source selection.

The firmware does not implement the DSP, other physical button controls, or Wi-Fi/Squeezelite functionality described by the separate web-flasher page.

### Work in progress

The boombox plays announcements from the SD card: `poweron.mp3` once at startup before Bluetooth starts, `connect.mp3` when a Bluetooth device connects, and `disconnect.mp3` when a connected device disconnects. An announcement briefly interrupts any Bluetooth or AUX audio, and AUX detection ignores the line input for one second afterward. Format a microSD card as FAT32, copy the files from [`assets/announcements`](assets/announcements) to the card's **root**, insert it, and restart the AudioKit. The supplied files are 44.1 kHz stereo MP3s; use the same format for replacements. Start with low amplifier volume. Announcements are optional: if there is no SD card, or none of the three files is on it, at startup, announcements are disabled until the next reboot and the boombox works normally without them. If only some files are present, an error is printed for each missing one and the boombox continues without it. The MP3 decoder uses the ESP32-A1S PSRAM (the serial monitor prints the PSRAM size at startup); if PSRAM is unavailable and memory is low while Bluetooth is connected, the announcement is skipped instead of risking a crash.

On the AudioKit, SD uses GPIO 13, which is shared with KEY2. Ensure the board's SD-related switches are set for SD operation.

### Multiroom audio with Squeezelite-ESP32

As an alternative to our Bluetooth firmware, compatible OpenBoombox hardware can run the Wi-Fi-based [Squeezelite-ESP32](https://github.com/sle118/squeezelite-esp32) firmware and connect to a [Lyrion Music Server](https://lyrion.org/). This enables synchronized playback with other compatible players in different rooms, similar to a Sonos multiroom system. Setting up the firmware, network, and server is better suited to technically adept users.

Squeezelite-ESP32 is separate firmware: install and configure it for your board and audio hardware, and run Lyrion Music Server on your network. The Bluetooth/AUX firmware in this repository does not itself implement Squeezelite or multiroom synchronization.

### Build and upload

1. Install [PlatformIO](https://platformio.org/install), either as a VS Code extension or as the CLI.
2. Connect the ESP32-A1S AudioKit to your computer with a USB data cable.
3. From the repository root, build and upload using the PlatformIO CLI:

   ```sh
   pio run -e esp32-a1s-audiokit
   pio run -e esp32-a1s-audiokit -t upload
   pio device monitor -b 115200
   ```

   Alternatively, open the repository in VS Code and use PlatformIO's Build, Upload, and Serial Monitor commands. Select the correct serial port if it is not detected automatically. If the board does not enter download mode, hold BOOT while tapping RST, then release BOOT and retry.
4. Once the serial monitor reports that the device is ready, pair with **OpenBoombox**. If initialization fails, check the serial output and confirm that the board is an ES8388 AudioKit revision.

The configuration in [`platformio.ini`](platformio.ini) uses the `esp32dev` board, the Arduino framework, and `huge_app.csv`. Its pre-build script, [`fix_audio_driver.py`](fix_audio_driver.py), adds ESP32-S3 guards to two headers in the locally installed audio-driver dependency.

### Web flasher status

The repository also includes a [web-flasher page](index%20%282%29.html) and Bluetooth and Squeezelite manifests. These refer to prebuilt binaries under `firmware/`, but those binaries are not included in this repository. The page's advertised features therefore should not be taken as features of the included PlatformIO firmware, and the web flasher is not ready to use without supplying the matching binaries.

## Dependencies and acknowledgments

Our firmware is based on libraries by Phil Schatzmann and contributors:

- [arduino-audio-tools](https://github.com/pschatzmann/arduino-audio-tools)
- [arduino-audio-driver](https://github.com/pschatzmann/arduino-audio-driver)
- [ESP32-A2DP](https://github.com/pschatzmann/ESP32-A2DP)
- [arduino-libhelix](https://github.com/pschatzmann/arduino-libhelix)

PlatformIO retrieves these dependencies when building the project. Consult the individual projects for their documentation and license terms.

## License

OpenBoombox is licensed under the [GNU General Public License, version 3](LICENSE) (GPL-3.0). Third-party dependencies retain their own licenses.
