#include "Settings.h"

#include <FS.h>
#include <SPIFFS.h>
#include <ArduinoJson.h>
#include <mbedtls/sha256.h>

static const char *const CONFIG_FILE = "/config.json";

static String toHex(const uint8_t *bytes, size_t length)
{
  String hex;
  char digits[3];
  for (size_t i = 0; i < length; i++)
  {
    snprintf(digits, sizeof(digits), "%02x", bytes[i]);
    hex += digits;
  }
  return hex;
}

void Settings::load()
{
  if (!SPIFFS.begin(true)) // formats it when the device is new
  {
    Serial.println("Failed to mount the file system");
    return;
  }
  File file = SPIFFS.open(CONFIG_FILE, "r");
  if (!file)
  {
    Serial.println("Nothing is set up yet");
    return;
  }
  DynamicJsonDocument json(1024);
  if (deserializeJson(json, file) != DeserializationError::Ok)
  {
    Serial.println("Failed to read the settings");
    return;
  }
  serverName = json["server"] | "";
  secretKey = json["key"] | "";
  // Up to v0.5.15 these two were stored as texts
  if (json.containsKey("useWifi"))
  {
    useWifi = json["useWifi"].as<int>() != 0;
  }
  if (json.containsKey("tempOffsetBME"))
  {
    temperatureOffset = json["tempOffsetBME"].as<float>();
  }
}

void Settings::store() const
{
  StaticJsonDocument<512> json;
  json["server"] = serverName;
  json["key"] = secretKey;
  json["useWifi"] = useWifi ? 1 : 0;
  json["tempOffsetBME"] = temperatureOffset;

  File file = SPIFFS.open(CONFIG_FILE, "w");
  if (!file || serializeJson(json, file) == 0)
  {
    Serial.println("Failed to store the settings");
  }
}

void Settings::setServer(String address)
{
  address.trim();
  address.toLowerCase();
  const int scheme = address.indexOf("://");
  if (scheme >= 0)
  {
    address.remove(0, scheme + 3);
  }
  while (address.endsWith("/"))
  {
    address.remove(address.length() - 1);
  }
  if (address == serverName)
  {
    return;
  }
  if (!serverName.isEmpty())
  {
    secretKey = ""; // the new server must not learn the key for the old one
  }
  serverName = address;
}

const String &Settings::key()
{
  if (secretKey.isEmpty())
  {
    uint8_t bytes[32];
    esp_fill_random(bytes, sizeof(bytes));
    secretKey = toHex(bytes, sizeof(bytes));
    store();
  }
  return secretKey;
}

String Settings::code()
{
  uint8_t hash[32];
  mbedtls_sha256_ret(reinterpret_cast<const uint8_t *>(key().c_str()), key().length(), hash, 0);
  return toHex(hash, 4);
}
