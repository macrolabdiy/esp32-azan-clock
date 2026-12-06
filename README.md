# ESP32 Azan Clock

A small desk clock that shows the next prayer with a live countdown and plays the azan at each prayer time.
Built with an ESP32-S3, a 1.3" OLED, a DFPlayer Mini and a 3D-printed arch enclosure.

▶ Video series: MacroLab DIY on YouTube
🖨 3D files: see the MakerWorld link in the video description (STL files are also in the `stl` folder here)

## Features
- Prayer times from the free [Aladhan API](https://aladhan.com) over WiFi (any city, any calculation method)
- Next prayer + countdown on the OLED, 12-hour clock, night dimming
- Plays a random azan MP3 from the SD card (up to 8 files)
- Volume knob, mute button (short press), test azan (hold 3 s)
- Optional: silent Fajr, silent Dhuhr on weekdays
- Keeps the last prayer times in memory if WiFi goes down; clear error messages on screen

## Parts
| Part | Notes |
|---|---|
| ESP32-S3 dev board (N16R8) | any ESP32-S3 with GPIO 1, 2, 8, 9, 17, 18 |
| 1.3" OLED, SH1106, I2C (4 pins) | address 0x3C |
| DFPlayer Mini + microSD card (FAT32) | |
| Speaker 4 Ω 3 W (about 35 x 25 mm) | |
| 10k potentiometer (B10K) + knob | |
| Tactile push button (12 x 12 mm) | |
| 1 kΩ resistor | between ESP GPIO17 and DFPlayer RX |
| 470 µF 25 V capacitor | across DFPlayer VCC / GND |
| Perfboards, wires, M2 / M3 screws | |
| USB-C cable + 5 V 2 A charger | |

## Wiring
| From | To |
|---|---|
| OLED VCC / GND / SDA / SCL | 3V3 / GND / GPIO8 / GPIO9 |
| DFPlayer VCC / GND | 5V / GND |
| DFPlayer RX | GPIO17 **through 1 kΩ** |
| DFPlayer TX | GPIO18 |
| DFPlayer SPK1 / SPK2 | speaker + / − |
| Pot outer legs / middle leg | 3V3 and GND / GPIO1 |
| Button | GPIO2 and GND |

⚠ Never connect 5V to GND. Check for shorts with a multimeter before plugging in USB.

## SD card
1. Format the card as **FAT32**.
2. Make a folder named `mp3` in the root of the card.
3. Put your azan files inside, named `0001.mp3`, `0002.mp3`, … (up to `0008.mp3`).
4. Set `NUM_AZAN_FILES` in the code to the number of files you added.

Azan audio files are **not included**. Use recordings you have the right to use.

## Software
1. Install the Arduino IDE and the **esp32** boards package (by Espressif).
2. Library Manager: install **U8g2**, **DFRobotDFPlayerMini**, **ArduinoJson** (v7).
3. Open `azan_clock/azan_clock.ino` and edit the **SETTINGS** block:
   - `WIFI_NAME`, `WIFI_PASS` (2.4 GHz WiFi)
   - `CITY`, `COUNTRY` (English, use `%20` for spaces)
   - `METHOD` (calculation method used in your country)
   - `UTC_OFFSET_HOURS`, `DST_HOURS`
   - optional: `FAJR_SILENT`, `DHUHR_SILENT_WEEKDAYS`, `MAX_VOL`, night dimming
4. Board: **ESP32S3 Dev Module**. Upload.

Never share your real WiFi password if you post your own copy of the code.

## 3D printing
`enclosure/azan_enclosure.scad` is the editable OpenSCAD design. Ready STLs are in `stl/`:

| File | Print |
|---|---|
| `azan_front.stl` | front face down on the bed |
| `azan_trim.stl` | the coloured arch line, inlaid 0.6 mm into the front (optional, second colour) |
| `azan_body.stl` | back wall on the bed |
| `azan_knob.stl`, `azan_cap.stl`, `azan_nut.stl`, `azan_clamp.stl` | small parts |

PLA works fine. Measure your own modules: boards from different sellers can be slightly different sizes. To change a size, edit the number in the .scad file, set `PART` to the part name, Render (F6) and Export STL.

## License
- Code: MIT (see `LICENSE`)
- 3D design: CC BY-NC 4.0 (free to use and remix for non-commercial use, please credit MacroLab DIY)
