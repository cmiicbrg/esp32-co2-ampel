#pragma once

#include <Arduino.h>

/**
 * What someone sets up, and the key of the device. Kept in /config.json.
 */
class Settings
{
public:
  bool useWifi = true;
  float temperatureOffset = -3.0; // of the BME280, which is warmed by the board

  void load();
  void store() const;

  // Host name of the server, with a port if it is not 443. Empty: nothing is sent
  const String &server() const { return serverName; }
  // Takes what people type, such as https://sensors.example.org/
  void setServer(String address);

  // The device makes up its key itself. Both need the Wi-Fi to be on, because
  // only then the random numbers of the ESP32 are really random.
  const String &key();
  // The start of the key's checksum. Whoever approves the device compares it.
  String code();

private:
  String serverName;
  String secretKey;
};
