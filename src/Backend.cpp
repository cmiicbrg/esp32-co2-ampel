#include "Backend.h"

#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include "RootCertificates.h"

static const char *const DEVICE_TYPE = "co2-ampel";

// They stay connected from one reading to the next: connecting takes the ESP32 about four seconds, because of
// the certificate, and the device does nothing else meanwhile
static WiFiClientSecure client;
static HTTPClient http;

static int post(Settings &settings, const char *path, const JsonDocument &json)
{
  String body;
  serializeJson(json, body);
  http.begin(client, "https://" + settings.server() + "/api/v1/" + path);
  http.addHeader("Authorization", "Bearer " + settings.key());
  http.addHeader("Content-Type", "application/json");
  const int status = http.POST(body);
  if (status < 0)
  {
    Serial.printf("The server can't be reached: %s\n", HTTPClient::errorToString(status).c_str());
  }
  else if (status >= 400)
  {
    Serial.printf("The server answers %d: %s\n", status, http.getString().c_str());
  }
  http.end(); // stays connected if the server allows it
  return status;
}

bool sendToBackend(Settings &settings, const String &serial, const JsonDocument &reading)
{
  client.setCACert(ROOT_CERTIFICATES);
  client.setHandshakeTimeout(15);
  http.setUserAgent(String(DEVICE_TYPE) + "/" + VERSION);
  http.setConnectTimeout(10000);
  http.setTimeout(10000);

  int status = post(settings, "readings", reading);
  if (status == HTTP_CODE_UNAUTHORIZED)
  {
    StaticJsonDocument<128> device;
    device["type"] = DEVICE_TYPE;
    device["serial"] = serial;
    status = post(settings, "devices", device);
    if (status == HTTP_CODE_ACCEPTED)
    {
      Serial.printf("Waiting for approval with the code %s\n", settings.code().c_str());
    }
  }
  return status > 0;
}
