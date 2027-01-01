# C5CYD user guide

For firmware 0.18. There is a [PDF for printing](C5CYD-user-guide.pdf) too. To flash and wire the boards, see the [main page](../README.md).

Everything starts from the main screen. On the other screens, the green button at the bottom takes you back.

- [Menu map](#menu-map)
- [The main screen](#the-main-screen)
- [How to do each job](#how-to-do-each-job)
- [Settings](#settings)
- [Orange messages](#orange-messages)
- [What the CYD remembers](#what-the-cyd-remembers)

## Menu map

Five places on the main screen open another screen: the file box, the frequency, Repeat, Settings and START.

![Menu map: which screen each button on the main screen opens](guide/menu-map.png)

## The main screen

![The main screen with its buttons numbered](guide/main.png)

| No. | Button | What a tap does |
|---|---|---|
| 1 | File box | Opens the file list, where you also find the contest card. |
| 2 | 13 cm / 6 cm | Changes the band. Each band keeps its own frequency. |
| 3 | Frequency | Opens the QO-100 channels, your own memories and "Type MHz". |
| 4 | Symbol rate | Steps through 125, 250 and 333 kS. |
| 5 | − and + | Changes the level by 5 %. It is 0 each time the CYD is switched on. |
| 6 | Repeat | Opens a page with five choices, including stills only and videos only. |
| 7 | Seconds | Sets how long each file is sent when several are repeated. It is only there in that case. |
| 8 | Settings | Callsign, aerial, test mode, frequency offset, Wi-Fi and screen. |
| 9 | START | Starts sending. When it is grey, the orange line above it says what is missing. |
| 10 | C5 status | Green and "C5 ready" means the C5 is answering. |

## How to do each job

### Send a file or test card

1. Tap the file box.
2. Use Up and Down to find the file, then tap it. Built-in cards are at the end of the list and set their own symbol rate.
3. Check the band, frequency and symbol rate.
4. Press + to raise the level.
5. Press START TRANSMITTING. Press STOP to end.

![The file list](guide/files.png)

### Send stills, videos or both

1. Put the uSD card in.
2. Tap the Repeat button and choose all files, all stills or all videos.
3. On the main screen, tap the button next to Repeat and type the seconds for each file, from 5 to 3600. Type 0 to play each file in full.
4. Press START. With stills only or videos only, the CYD starts with the first one it finds and looks for the others while it is on air. Until it finds another, the first one repeats.

![The Repeat page, and the main screen with the seconds button](guide/repeat.png)

Press STOP before you switch the CYD off, because that is when it stores what it found. After that it only looks at new or changed files.

If a file is taken for the wrong kind, rename it on the PC so that its name begins with "still" or "video".

### Send a contest card

Enter your callsign in Settings first. Each band has its own code.

1. Tap the file box, then Contest.
2. Tap Locator, type it and press OK. The CYD makes a new code for each band.
3. Check the band at the bottom right, and tap it to change it.
4. Press Back.
5. Raise the level and press START.

![The contest card page with its buttons numbered](guide/contest.png)

| No. | Button | What a tap does |
|---|---|---|
| 1 | Portable | Puts /P behind your callsign, or takes it off. |
| 2 | Locator | Lets you type it. A new locator brings new codes. |
| 3 | Code | Lets you type your own 4-digit code for this band. |
| 4 | Band text | Changes the band name on the card. This brings a new code. |
| 5 | Colours | Steps through eight colour pairs. |
| 6 | New codes | Makes a new code for both bands. |
| 7 | Band | Changes between 13 cm and 6 cm, here and on the main screen. |
| 8 | Back | Returns to the main screen with the contest card chosen. |

The card is a picture only. It has no sound, and the code is not in the programme name.

### Add /P to your callsign

1. Tap Settings.
2. Tap "/P: off", next to your callsign, so that it says "/P: on".
3. Press Back.

This counts for the contest card and the built-in cards. The Portable button on the contest card page is the same setting. Files from the uSD card keep the callsign they were made with.

### Go back from the contest card to a file

1. Tap the file box. The file list opens, with the contest card in orange.
2. Use Up and Down to find the file you want, then tap it.

![The file list with the contest card in orange](guide/files-contest.png)

### Use a QO-100 channel

1. Tap the frequency. If you see "My memories" at the top, press QO-100 at the bottom.
2. Tap a channel. This sets 13 cm, the frequency and 333 kS.
3. Read the orange line on the main screen: it gives the frequency to receive on.

![The QO-100 channels, and the main screen with one chosen](guide/qo-100.png)

These are the narrow channels of the [BATC / AMSAT-DL band plan](https://wiki.batc.org.uk/QO-100_WB_Bandplan), version 3. Check the current plan before you transmit.

### Store a frequency of your own

1. Tap the frequency. If you see "QO-100" at the top, press "My memories" at the bottom.
2. Tap an empty place. It starts with the frequency and symbol rate in use.
3. Tap Frequency, Symbol rate or Name to change them.
4. Press Save.

![My memories, and the page for one memory](guide/memories.png)

Tap a full memory to use it. To alter one, press Change first and then tap it. "Empty it" clears it.

### Type a frequency without storing it

1. Tap the frequency, then "Type MHz".
2. Press Delete to remove the old digits and type the new ones in MHz.
3. Press OK. A 6 cm frequency also changes the band.

### Practise without transmitting

1. Tap Settings, then "Test mode: off" so that it says ON.
2. Press Back. The start button now says "START TEST (no RF)".

Test mode is off again the next time the CYD is switched on.

### Correct a signal that is off frequency

1. Let the C5 run for 3 to 4 minutes to warm up, and measure the signal on your receiver.
2. Press STOP. Tap Settings, then Frequency offset.
3. Check that the band at the top left is the one you measured.
4. Press "Type the measured MHz", type what the receiver showed and press OK. You can also use −10, −1, +1 and +10 kHz: minus if the signal is too high.
5. Press Back.

![The Frequency offset page](guide/offset.png)

The other band follows by calculation until you give it an offset of its own. "Clear both bands" removes the offset from both. The screens keep showing the frequency you set.

### Change settings from a phone or PC

1. Tap Settings, "Wi-Fi, time, settings page", then "Choose network".
2. Scan the code with a phone, or join C5CYD-setup with the password shown.
3. Open http://192.168.4.1 if the page does not open by itself.
4. Pick your home network, type its password and press "Save and connect".
5. From then on, open http://c5cyd.local on your home network.

![The Wi-Fi page with the code to scan](guide/wifi.png)

Wi-Fi goes off while the CYD transmits. Level, start and stop are only on the CYD's own screen.

## Settings

Press Back when you have finished, because that is when the CYD stores the changes.

![The Settings page with its buttons numbered](guide/settings.png)

| No. | Button | What a tap does |
|---|---|---|
| 1 | Callsign | Opens the keyboard. |
| 2 | /P | Adds /P to your callsign, or takes it off. |
| 3 | Aerial | Steps through the C5's own setting, the internal aerial on the C5 board and an external aerial on the IPEX socket. |
| 4 | Test mode | Runs everything with the C5's RF stage off. |
| 5 | Frequency offset | Corrects a C5 that comes out beside the set frequency. |
| 6 | Wi-Fi, time, settings page | Connects the CYD to your network. |
| 7 | uSD test | Reads the card without a break and counts dropouts, without transmitting. |
| 8 | Calibrate | Sets the touch again. Touch the tip of each arrow. |
| 9 | Swap colours | For a screen that looks like a negative. |
| 10 | Turn screen | Turns the picture and the touch upside down, for a case that holds the CYD the other way up. |

If the touch is too far out to reach Calibrate, switch the CYD off and on, and hold the screen when it says "Hold the screen now to calibrate the touch".

## Orange messages

| The screen says | What to do |
|---|---|
| Raise the level to start | Press + on the main screen. |
| Enter your callsign in Settings | Tap Settings, then Callsign. |
| Contest card: tap the box above, then Contest | Tap the file box, then Contest, and type a locator. |
| This file needs a higher symbol rate | Tap the symbol rate. A 250 kS file also plays at 333 kS, but not at 125 kS. |
| No reply from the C5: check wires and power | Check the C5's USB lead and the four wires. |
| Wait for the C5 | Wait a few seconds: the C5 is still stopping. |
| No uSD card found (FAT32): tap the file box to retry | Put the card in, then tap the file box. |
| uSD: this card is exFAT, it must be FAT32 | Format the card as FAT32 on the PC. This erases it. |
| Looking for more stills, or Looking for more videos | Nothing. The CYD is checking the other files while it transmits. |
| No stills found, or No videos found, on the uSD card | Tap Repeat and choose all files, or rename the files. |
| With the offset this is outside the C5's range | Change the frequency or the offset. |
| Note: outside the UK amateur segments | You can still start. Check your licence and the band plan first. |
| Receive on ... | Not a fault: this is the QO-100 frequency to listen on. |

## What the CYD remembers

It keeps everything when it is switched off, except two things: the level goes back to 0, and test mode goes back to off.
