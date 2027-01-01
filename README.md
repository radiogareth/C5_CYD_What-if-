# C5CYD: DATV from a Cheap Yellow Display and an ESP32-C5

Play videos, pictures and test cards from a Cheap Yellow Display (CYD) through a Waveshare ESP32-C5-Zero, as a DVB-S2 amateur television signal on 13 cm or 6 cm. The CYD is the touch-screen player. The C5 does the DVB-S2 coding and transmits a few milliwatts. No PC or Raspberry Pi is needed while transmitting.

## [Flash both boards from your browser](https://radiogareth.github.io/C5_CYD_What-if-/flasher/)

Use Chrome or Edge on a computer. There is nothing to install.

![The CYD's main screen, the screen while transmitting, the file list and the contest card](docs/screens.png)

## [User guide](docs/guide.md)

Every screen and button, with pictures and a menu map. There is a [PDF](docs/C5CYD-user-guide.pdf) for printing.

## Status: beta (0.18)

| Working on real boards | Not confirmed on real boards yet |
|---|---|
| Flashing both boards, and the serial link between them | Repeating only the stills |
| Reception on 13 and 6 cm | The contest card's new layout on air (an earlier layout was received) |
| Pictures and videos with sound from the uSD card at 250 kS | Memories kept after a power-off |
| The built-in test card, and a video with sound, at 333 kS | Turning the screen round |
| Repeating only the videos, and a long file list | |
| The contest card, and the frequency offset | |
| The built-in photo, and the Wi-Fi setup | |

### New since 0.5

- **333 kS works.** The C5 used to send about 20 filler frames a second, and receivers showed only flashes of picture. This needs the new C5 firmware.
- **Contest card:** your callsign, a 4-digit code and your locator as a picture that the CYD makes by itself, with no PC or uSD card. Each band has its own code.
- **Frequencies:** the 14 QO-100 narrow channels, ten memories of your own, and an offset for a C5 that comes out beside the set frequency.
- **Repeat** all files, all stills or all videos, with a set time for each file.
- **uSD playback** is sturdier, and the list holds **250 files**. If a card can't be used, the CYD says why, and **Settings > uSD test** checks a card without transmitting.
- **Settings** also has /P for portable use, and "Turn screen" for cases that hold the CYD the other way up.

To update from 0.5, flash **both** boards and leave "Erase device" unticked to keep your settings.

Reports of what works and what doesn't are welcome under [Issues](https://github.com/radiogareth/C5_CYD_What-if-/issues).

**For licensed radio amateurs only.** You are responsible for staying inside your licence and band plan. Start with a dummy load. The output needs a filter before any amplifier.

## What you need

- A CYD, type **ESP32-2432S028R**
- A **Waveshare ESP32-C5-Zero**
- Two USB data leads and four short wires
- Optional: a uSD card, formatted FAT32. Test cards and a photo are built in, so you can start without one.

## 1. Flash the boards

Open the [flasher page](https://radiogareth.github.io/C5_CYD_What-if-/flasher/) and follow it for each board.

- **C5:** choose the port called "USB JTAG/serial debug unit". If it is not listed, hold BOOT while plugging it in.
- **CYD:** choose the "CH340" or "USB Serial" port. If it cannot connect, hold BOOT while it tries.

To flash without the internet, press **Code > Download ZIP** above, unpack the whole zip and double-click `START-FLASHER.bat` on Windows, or run `python flasher/start-flasher.py` elsewhere. This needs Python.

## 2. Wire them together

Do this with the power off.

| CYD | ESP32-C5-Zero | Job |
|---|---|---|
| GND (CN1) | GND | common ground |
| IO27 (CN1) | GP12 | stream to the C5 |
| IO22 (CN1) | GP11 | replies |
| IO35 (P3) | GP9 | send / wait |

Power each board from its own USB lead. Do not join the 3.3 V or 5 V pins.

## 3. First run

1. The top right corner of the CYD should say **C5 ready** with a green dot. If not, check the wires.
2. In **Settings**, enter your callsign and turn **Test mode** on. Test mode runs everything but keeps the C5's RF stage off.
3. Choose "Built-in test card 250 kS", raise the level from 0, press Start and leave it for a few minutes. "C5 padding" should stay near 0 %.
4. Turn Test mode off and repeat into a dummy load with a receiver near by, starting with a low level.

If the touch is off, hold the screen during start-up to calibrate it. If the colours look like a negative, use **Settings > Swap colours**.

![The built-in photo as transmitted at 250 kS, with a yellow marker that moves to show the picture is live](docs/transmitted-250kS.jpg)

## 4. Make your own files for the uSD card

**Windows, with nothing else to install:** download the C5CYD Converter zip from [Releases](https://github.com/radiogareth/C5_CYD_What-if-/releases), unpack it and open `C5CYD Converter.exe`. Windows warns that it is not signed: choose **More info > Run anyway**. Drop in videos and pictures, pick where a video starts and how long it runs, and press Convert. **Play result** shows what will be transmitted.

![The converter's window](docs/converter.png)

**From the source, on a PC or Pi:** you need Python 3 and ffmpeg. `python converter/converter_app.py` opens the same window; `pip install tkinterdnd2` adds drag and drop, and a Pi also needs `sudo apt install python3-tk`. There is a command line version too:

```
python converter/make_ts.py
python converter/make_ts.py --call MYCALL --card bars --card moving clip.mp4 photo.jpg
```

The first form asks what it needs. Copy the `.ts` files to the top folder of the card. A 250 kS file also plays at 333 kS, but not at 125 kS. Each picture becomes a 30 second file (`--seconds` changes it), so "Repeat all files" makes a slide show.

Put the files in the top folder of the card, because folders are not read. The CYD lists up to 250 files, with names of up to 62 letters.

### Playing them

- Tap **Repeat** and choose this file, all files, all stills, all videos or play once. "All" means the files on the card, whichever file was chosen before. Without a card, it means the built-in pictures for the symbol rate you have set. Files made for a faster symbol rate than the one set are skipped.
- The button next to Repeat sets how many seconds each file is sent for, from 5 to 3600. Longer files are cut and shorter ones repeat. 0 plays each file at its full length.
- The CYD looks inside each file: movement or sound makes it a video. With stills only or videos only, it starts with the first one it finds and looks for the others while it is on air. Press STOP before you switch off, so that it stores what it found.
- If a file is sorted wrongly, rename it so that its name begins with `still` or `video`.

### If the card does not work

Use **Settings > uSD test**. It reads the card without a break, counts dropouts and does not transmit. The card must be FAT32, not exFAT or NTFS. If a card has hung, unplug the CYD **and** the C5 for ten seconds, because the C5's wires can keep the CYD partly powered.

## 5. Wi-Fi, clock and settings page (optional)

1. On the CYD, open **Settings > Wi-Fi, time, settings page > Choose network**. Scan the code with a phone, or join `C5CYD-setup` with the password on the screen.
2. The page should open by itself; if not, go to `http://192.168.4.1`. Pick your network, type its password and press "Save and connect".
3. After that the page is at `http://c5cyd.local`, or at the address on the CYD's Wi-Fi screen.

The CYD only uses 2.4 GHz Wi-Fi, and switches it off while transmitting. The level, start and stop are only on the CYD's screen. The Wi-Fi password is stored in the CYD without encryption, and anyone on your home network can open the settings page.

## 6. Put your own pictures in the CYD (optional)

```
python converter/make_media.py --photo shack.jpg --video clip.mp4 --tx shack.jpg --name "My shack"
```

`--photo` and `--video` are shown when the CYD starts. `--tx` adds a picture to transmit at 125, 250 and 333 kS. Any of the three can be left out. Then run `python flasher/start-flasher.py` and flash the CYD from your own copy; the online flasher only has the standard pictures.

`python converter/make_media.py --remove` takes the pictures out again.

## Building it yourself

### CYD, with the Arduino IDE

> [!IMPORTANT]
> Set **Tools > Partition Scheme > Huge APP (3MB No OTA/1MB SPIFFS)** before you compile. With the default scheme the build stops with "Sketch too big".

Choose the right board in step 2, or the build stops with "WRONG BOARD SELECTED".

1. Install the board package "esp32 by Espressif Systems" (tested with 3.3.13) and the library "LovyanGFX".
2. Open `cyd-player/C5CYD/C5CYD.ino` and choose the board "ESP32 Dev Module".
3. Set the partition scheme as above, then Upload.

The Arduino IDE does not write the start-up photo or the photo to transmit; those come from the flasher page. The pins are in `config.h`.

### C5, with ESP-IDF

The C5 firmware is not an Arduino sketch. With ESP-IDF 6.1.1:

```
cd c5-firmware/source
idf.py set-target esp32c5
idf.py build
```

`c5-firmware/changes-from-C5CAST-0.3.diff` shows what was changed from C5Cast 0.3.

## Good to know

- Frequencies start at 2330 and 5665 MHz. The orange note on the screen is only about the UK band plan.
- The level always starts at 0. The C5 stops by itself 3 seconds after the CYD goes quiet.
- The built-in cards are 10 second loops, so leave Repeat on "Repeat this file". Your callsign is sent as the programme name and is not in the picture; the contest card does show it.
- The C5 restarts its transmitter every 15 minutes, with a short gap.
- "Filler frames" are a normal part of DVB-S2 and receivers skip them. Expect about 10 a minute at 125 kS, 20 at 250 kS and close to none at 333 kS. The count starts again every 15 minutes, with the C5's transmitter. Many more means that data is arriving late.
- When idle, the C5 still offers the original beacon's Wi-Fi dashboard, `C5_13-6CM_BEACON`, with the default password `pdxbeacon`. Change the password there if others are in range.
- The C5 still works over USB with the C5Cast panel on a PC or Raspberry Pi.

## Credits and licences

This project is [GPL-3.0](LICENSE) and stands on other people's work:

- **[ESP32-C5 13/6 cm DATV beacon](https://github.com/Photoluis/ESP32-C5_13-6CM_pdx-datv-beacon)** by Luigi D'Arcangelo, IZ7PDX (Photoluis), GPL-3.0. It is the heart of the C5 firmware: the DVB-S2 encoder and the use of the Wi-Fi radio as a modulator.
- **[C5Cast 0.3](http://www.g8lce.com/c5cast.html)**, GPL-3.0, which added live streaming into the C5 and is the direct starting point of this firmware.
- [ESP Web Tools](https://github.com/esphome/esp-web-tools), Apache-2.0, in `flasher/esp-web-tools`.
- [LovyanGFX](https://github.com/lovyan03/LovyanGFX), in the CYD firmware ([licence](docs/LovyanGFX-license.txt)).
- The letters on the contest card come from [DejaVu Sans Bold](https://dejavu-fonts.github.io/) ([licence](docs/DejaVu-license.txt)).
- The [Arduino core for ESP32](https://github.com/espressif/arduino-esp32), LGPL-2.1, and [ESP-IDF](https://github.com/espressif/esp-idf), Apache-2.0.
