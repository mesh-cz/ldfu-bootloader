// LDFU updater: the OLED (SSD1306 128x64; built into the Heltec V4 and V3, an
// optional one on the XIAO I2C pins D4/D5). Shows a logo after the start,
// then a status line (Bluetooth, USB, frequency, power, stored firmwares) over
// the repeaters heard (board, signal, age, a mark), the Bluetooth pairing
// passkey, the update progress (rate, time left, signal both ways) and its result,
// and a menu for the one button (board.h PIN_USER_BTN, read in main.cpp):
// a press lights the dark display, the next one opens the menu; there a short
// press goes to the next item, a press held 1 s chooses it. Items: Wi-Fi on/off,
// connect a phone (QR to join the network, QR to open the page), another
// network (hotspot, home Wi-Fi: name, address, QR of the page there), Wi-Fi after
// the start, power, battery and info, forget Bluetooth devices, power off.
// Turns off after 2 minutes without activity. Text without diacritics (the
// built-in font).
#pragma once
#include <stdint.h>

namespace display
{
  bool begin();                                   // false: no display found
  void task();                                    // call from loop()
  void wake();                                    // activity: display on, redraw
  void set_config(uint32_t freq, int8_t power);   // configured frequency and power
  void fw_changed();                              // stored firmwares changed: recount them
  void usb_activity();                            // a command came over USB (the USB icon)
  bool present();                                 // a display was found (the menu works)
  void button(bool held);                         // a press: short, or held 1 s
  void wifi_changed(bool show);                   // Wi-Fi on/off or new password; show: the QR codes to connect
  void off_screen(bool low_battery);              // before power off: "press RST" for 3 s, then dark

  // Update session (session.cpp)
  void session_start(uint32_t id, uint32_t freq, uint32_t total, const char *fw_name);
  void session_progress(const char *stage, uint32_t base, uint32_t total, int rssi, int rrssi, uint32_t hold_ms);
  void session_done(bool ok, const char *msg);

  // Own firmware update (ota.cpp): progress in bytes; err: the upload failed
  void ota_progress(uint32_t done, uint32_t total, const char *err);
}
