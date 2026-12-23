// S3CYD - settings you may want to change. GPL-3.0
#pragma once
#define APP_VERSION "0.1"

// ---- wires from the CYD to the ESP32-S3 camera board -----------------------------------------------------
// CYD GPIO27 (CN1)  -> camera board RX0 (GPIO44)   commands
// CYD GPIO22 (CN1)  <- camera board TX0 (GPIO43)   what the beacon says
// CYD GND           -- camera board GND
#define LINK_TX_PIN   27
#define LINK_RX_PIN   22
#define LINK_BAUD     115200      // fixed in the beacon firmware

// ---- RGB LED on the back (lit when low) ------------------------------------------------------------------
#define LED_R 4
#define LED_G 16
#define LED_B 17

// Shows a note when the frequency is outside the UK amateur segments. Set to 0 elsewhere.
// It is only a reminder: check your own licence and the current band plan.
#define UK_HINT 1
