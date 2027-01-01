// C5CYD - settings you may want to change. GPL-3.0
#pragma once
#define APP_VERSION "0.18-test"

// ---- wires from the CYD to the ESP32-C5-Zero -------------------------------------------------------------
// CYD GPIO27 (CN1)  -> C5 GP12   stream and commands
// CYD GPIO22 (CN1)  <- C5 GP11   replies
// CYD GPIO35 (P3)   <- C5 GP9    "wait / send" flow control
// CYD GND           -- C5 GND
#define LINK_TX_PIN   27
#define LINK_RX_PIN   22
#define LINK_CTS_PIN  35
#define LINK_BAUD     921600      // must match LINK_BAUD in the C5 firmware

// ---- ESP32-2432S028R uSD slot (its own SPI bus) ----------------------------------------------------------
#define SD_CS    5
#define SD_SCK   18
#define SD_MISO  19
#define SD_MOSI  23
#define SD_HZ    {8000000, 4000000, 1000000}   // tried in this order: the next one after a read error. A 333 kS file needs under 0.5 MHz

// ---- RGB LED on the back (lit when low) ------------------------------------------------------------------
#define LED_R 4
#define LED_G 16
#define LED_B 17

// ---- first-run values (everything is then set on the screen and remembered, except the level) ------------
#define DEF_CALL    ""
#define DEF_F13_KHZ 2330000u
#define DEF_F6_KHZ  5665000u

// Shows a note when the frequency is outside the UK amateur segments. Set to 0 elsewhere.
// It is only a reminder: check your own licence and the current band plan.
#define UK_HINT 1
