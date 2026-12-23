S3CYD 0.1 - a CYD as the touch-screen remote control of an ESP32-S3 camera DATV beacon
=====================================================================================
For the ESP32-S3-CAM_PDX DATV Beacon by IZ7PDX, v1.2.0 or v1.3.0, on an ESP32-S3 camera board:
https://github.com/Photoluis/esp32s3-cam-pdx-datv-beacon
The camera board's firmware is NOT changed. No phone, web page or Wi-Fi is needed.

Status: tested in an emulator against the beacon's own command code. Not yet tried on real boards.
For licensed radio amateurs only. Start with a dummy load and a low level.

1. FLASH THE CYD (ESP32-2432S028R)
   python flasher/start-flasher.py    then press the button, in Chrome or Edge.
   Plug in only the CYD while flashing: both boards show up as a CH340.
   This replaces a C5CYD player on the same CYD. To go back, flash C5CYD again.

2. WIRE (power off)
   CYD GND  (CN1)  --  camera board GND
   CYD IO27 (CN1)  ->  camera board RX0 (GPIO44)
   CYD IO22 (CN1)  <-  camera board TX0 (GPIO43)
   IO27 and IO22 are the same two CYD pins that C5CYD uses. IO35 is not needed.
   Power each board from its own USB lead. Do not join the 3.3 V or 5 V pins.
   Close any serial program on a PC that is using the camera board: anything it sends stops the beacon.

3. FIRST RUN
   Power the CYD, then the camera board. The top right corner should say "ready".
   If the camera board was already running, the CYD can't tell what it is doing without stopping it, so it waits for
   you to tap Connect.
   Enter your callsign in Settings if it isn't set, choose what to send, check the frequency and level, and tap START.

4. GOOD TO KNOW
   - Changes take effect at once but are lost when the camera board loses power, unless you tap
     Settings > "Save in the beacon". A uSD playlist is always saved, together with the other settings.
   - While transmitting, the beacon only accepts one command: stop. So change settings first, then start.
     The time on the screen is counted by the CYD; temperature and data gaps arrive at the end of each part.
   - After STOP the beacon restarts itself, which takes a few seconds. If it doesn't confirm that it has stopped, the CYD
     says so and keeps trying.
   - "Without a pause" still means a short gap whenever a part ends. The longest part is 1 hour (Timing).
   - 1000 kS is for ready-made cards only. The v1.3.0 standard card fits 125 kS only with FEC 5/6 or higher.
   - uSD test cards are the beacon's own .bin files (made with PDX Beacon Studio), in a folder called "beacon" on a
     FAT32 card in the CAMERA BOARD, not in the CYD. C5CYD's .ts files don't work here.
   - "My picture" and "My video" must already be stored in the beacon, from its web page or a PC.
   - The orange frequency is only a reminder about the UK band plan (config.h, UK_HINT).
   - Touch is off: hold the screen while the CYD starts. Colours look like a negative: Settings > Swap colours.

5. BUILDING IT YOURSELF
   Arduino IDE, board package "esp32 by Espressif Systems" 3.3.13, library "LovyanGFX", board "ESP32 Dev Module".
   Open S3CYD/S3CYD.ino. The pins are in config.h.

GPL-3.0, see LICENSE. LovyanGFX: docs/LovyanGFX-license.txt.
