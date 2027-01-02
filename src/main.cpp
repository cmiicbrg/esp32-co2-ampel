#include <Arduino.h>
#include <FS.h>          // this needs to be first, or it all crashes and burns...
#include <WiFiManager.h> // https://github.com/tzapu/WiFiManager
#include <ArduinoJson.h> // https://github.com/bblanchon/ArduinoJson

#include <Ticker.h>
#include "Average.h"
#include "Backend.h"
#include "Calibration.h"
#include "Settings.h"

#include "MHZ19.h"
#include "FastLED.h"
#include "ampelLeds.h"
#include <sstream>
#include <EEPROM.h>
#include <Wire.h>
#include <Adafruit_BME280.h>

// Set to false to prevent leaking secrets in serial console
#define CO2_WIFI_DEBUG false
#define CO2_LIGHT_DEBUG false

/* WiFi */
#define START_SETUP_PIN 0
#define RECONNECT_INTERVAL 60000
#define MAX_HOTSPOT_SECONDS 900
#define SEND_INTERVAL 60000
#define RESTART_WITHOUT_SERVER 86400000 // 24 hours

bool isWiFiOK = false;
unsigned long reconnectTimer = 0;
bool shouldShowPortal = false;
Settings settings;
unsigned long sendTimer = 0;
unsigned long lastServerAnswerTimer = 0;

WiFiManager wm;
char approvalCodeHTML[100] = "";
WiFiManagerParameter approvalCodeParam(approvalCodeHTML);
WiFiManagerParameter serverParam("server", "Server, e.g. sensors.example.org. The device gets a new approval code when you change it.", "", 100);
WiFiManagerParameter useWifiParam("useWifiID", "Use Wifi 1/0", "1", 1);
WiFiManagerParameter tempOffsetBMEParam("tempOffsetBME", "Temperature offset for BME", "", 8);
WiFiManagerParameter calibrateNowParam("calibrateNow", "Calibrate MH-Z19B to 400 ppm when this hotspot closes 1/0", "0", 1);

/* MH Z19B */
#define RX_PIN 16
#define TX_PIN 17
#define BAUDRATE 9600 // Native to the sensor (do not change)
#define MEASUREMENT_INTERVAL 10000
MHZ19 myMHZ19;
HardwareSerial mySerial(2);
unsigned long getDataTimer = 0;
bool MHZ19OK = false;
bool isMHZ19SetUp = false;
bool shouldCalibrate = false;
float sensorTemperature = NAN; // of the MH-Z19
unsigned long readCount = 0;

/* BME280 */
Adafruit_BME280 bme;
bool bmeOK = false;

/* What is sent once a minute */
Average averageCO2(0, 40000);
Average averageTemperature(-50, 100);
Average averageHumidity(0, 100);
Average averagePressure(300, 1100); // hPa

/* miscellaneous */
String chipId = "";

String deviceName = "CO2 Ampel ";

unsigned long getBlinkTimer = 0;

// Not cleared by a restart, only by a power cut
RTC_NOINIT_ATTR Calibration::State calibrationState;
Calibration calibration(calibrationState);

void setChipId()
{
  uint32_t lchipId = 0;
  for (int i = 0; i < 17; i = i + 8)
  {
    lchipId |= ((ESP.getEfuseMac() >> (40 - i)) & 0xff) << i;
  }
  chipId = String(lchipId);
}

void setupMHZ19()
{
  myMHZ19.begin(mySerial);
  if (myMHZ19.errorCode == RESULT_OK)
  {
    myMHZ19.setRange(5000);
    myMHZ19.autoCalibration(false);
    isMHZ19SetUp = true;
  }
  MHZ19OK = myMHZ19.errorCode == RESULT_OK;
}

void calibrateIfNeeded(int ppm, float sensorTemp)
{
  const Calibration::Action action = calibration.update(millis(), ppm, lroundf(sensorTemp));
  if (action != Calibration::NONE)
  {
    Serial.println(action == Calibration::TOO_LOW ? "CO2 readings are too low, calibrating .." : "CO2 readings are too high, calibrating ..");
    myMHZ19.calibrate();
    if (myMHZ19.errorCode == RESULT_OK)
    {
      calibration.calibrated(action);
    }
  }
}

void readCO2(float temperature)
{
  if (!MHZ19OK)
  {
    if (isMHZ19SetUp)
    {
      // Ask again, only a good answer clears the error
      myMHZ19.getCO2();
      MHZ19OK = myMHZ19.errorCode == RESULT_OK;
    }
    else
    {
      setupMHZ19(); // it didn't answer when the device started
    }
    if (MHZ19OK)
    {
      setPixel(4, green[0]); // it may have stopped blinking while it was red
    }
  }
  if (MHZ19OK)
  {
    float CO2;
    CO2 = myMHZ19.getCO2(); // Request CO2 (as ppm)
    bool isReadingOK = myMHZ19.errorCode == RESULT_OK;
    float mhzTemp = myMHZ19.getTemperature();
    isReadingOK = isReadingOK && myMHZ19.errorCode == RESULT_OK;
    sensorTemperature = isReadingOK ? mhzTemp : NAN;
    readCount++;
    if (isReadingOK && readCount > 4) // the first readings are often wrong
    {
      // Includes readings of 0, the library returns that if the sensor is so far off that it would be negative
      calibrateIfNeeded(CO2, mhzTemp);
    }
    if (CO2 > 0.0f && !(readCount <= 4 && CO2 > 1400)) // reading is sometimes zero or too high on the first readings -> don't publish obviously wrong values
    {
      showCO2(CO2);
      if (bmeOK)
      {
        showTemp(temperature);
      }
      FastLED.show();

      Serial.print("CO2 (ppm): ");
      Serial.println(CO2);
      averageCO2.add(CO2);
    }
  }
}

float readBME()
{
  if (!bmeOK)
  {
    return NAN;
  }
  const float temperature = bme.readTemperature();
  averageTemperature.add(temperature);
  averageHumidity.add(bme.readHumidity());
  averagePressure.add(bme.readPressure() / 100);
  Serial.print("Temp: ");
  Serial.println(temperature);
  return temperature;
}

void measure()
{
  readCO2(readBME());
}

double rounded(double value, int decimals)
{
  const double factor = pow(10, decimals);
  return round(value * factor) / factor;
}

void addAverage(JsonDocument &reading, const char *name, Average &average, int decimals)
{
  if (!average.isEmpty())
  {
    reading[name] = rounded(average.take(), decimals);
  }
}

/**
 * Sends the averages since the last time. Without a connection they are lost.
 */
void sendReading()
{
  StaticJsonDocument<512> reading;
  addAverage(reading, "co2_ppm", averageCO2, 0);
  addAverage(reading, "temperature", averageTemperature, 2);
  addAverage(reading, "humidity", averageHumidity, 1);
  addAverage(reading, "pressure", averagePressure, 1);

  JsonObject extra = reading.createNestedObject("extra");
  extra["version"] = VERSION;
  extra["uptime"] = millis() / 1000;
  extra["rssi"] = WiFi.RSSI();
  extra["temperature_offset"] = rounded(settings.temperatureOffset, 2);
  if (!isnan(sensorTemperature))
  {
    extra["sensor_temperature"] = rounded(sensorTemperature, 2);
  }
  extra["calibrations_too_low"] = calibration.tooLowCount();
  extra["calibrations_too_high"] = calibration.tooHighCount();

  if (isWiFiOK && !settings.server().isEmpty() && sendToBackend(settings, chipId, reading))
  {
    lastServerAnswerTimer = millis();
  }
}

void initFastLED()
{
  defineColors();
  FastLED.addLeds<CHIPSET, LED_PIN, COLOR_ORDER>(leds, NUM_LEDS);
  FastLED.clear();
  if (CO2_LIGHT_DEBUG)
  {
    Serial.println("cleared Fastled, setting 2 and 4 to green");
  }
  setPixel(2, green[0]);
  setPixel(4, green[0]);
  FastLED.show();
}

/**
 * What the portal shows. It keeps the values that were entered, so this is needed after every change.
 */
void fillPortal()
{
  snprintf(approvalCodeHTML, sizeof(approvalCodeHTML), "<p>Approval code: <b>%s</b><br>Number: %s</p>", settings.code().c_str(), chipId.c_str());
  serverParam.setValue(settings.server().c_str(), 100);
  useWifiParam.setValue(settings.useWifi ? "1" : "0", 1);
  tempOffsetBMEParam.setValue(String(settings.temperatureOffset).c_str(), 8);
  calibrateNowParam.setValue("0", 1);
}

void saveParams()
{
  Serial.println("Save params");
  settings.setServer(serverParam.getValue());
  settings.useWifi = strcmp(useWifiParam.getValue(), "0") != 0;
  String offset = tempOffsetBMEParam.getValue();
  offset.replace(',', '.');
  settings.temperatureOffset = offset.toFloat();
  settings.store();

  bme.setTemperatureCompensation(settings.temperatureOffset);
  shouldCalibrate = shouldCalibrate || strcmp(calibrateNowParam.getValue(), "1") == 0;
  lastServerAnswerTimer = millis(); // time without these settings doesn't count
  fillPortal();
}

/**
 * Settings from the build, so that the first flash is all it takes to set up a device. Anyone who gets such a
 * build can read the Wi-Fi password from it.
 */
void useBuildSettings()
{
#ifdef SERVER_ADDRESS
  if (settings.server().isEmpty())
  {
    settings.setServer(SERVER_ADDRESS);
    settings.store();
  }
#endif

#if defined(WIFI_SSID) && defined(WIFI_PASS)
  if (settings.useWifi)
  {
    WiFi.mode(WIFI_STA);
    if (!wm.getWiFiIsSaved()) // Only on first run
    {
      WiFi.begin(WIFI_SSID, WIFI_PASS);
    }
  }
#endif
}

/**
 * WiFiManager installs any firmware that is uploaded to its portal and has no setting to turn that off
 */
void blockFirmwareUpload()
{
  // Called before WiFiManager registers its own pages, the first one that matches is used
  for (const char *page : {R_update, R_updatedone})
  {
    wm.server->on(page, []() { wm.server->send(404); });
  }
}

/**
 * Returns when the Wi-Fi is set up or after the timeout of the portal
 */
bool startSetupHotspot()
{
  // The portal has no login, and WiFiManager would also open it to the Wi-Fi the device is connected to
  WiFi.disconnect();
  WiFi.mode(WIFI_AP);
  fillPortal();
  // Every page view starts WiFiManager's timeout again, so nobody is shut out while using the portal. This
  // limit is for the case that it never ends, because the device doesn't measure meanwhile.
  Ticker limit;
  limit.once(MAX_HOTSPOT_SECONDS, []() { wm.stopConfigPortal(); });
  const bool isConnected = wm.startConfigPortal((deviceName + chipId).c_str(), ("pass" + chipId).c_str());
  if (!settings.useWifi)
  {
    WiFi.mode(WIFI_OFF); // it is connected if the Wi-Fi was entered as well
    return false;
  }
  return isConnected;
}

void setupWifi()
{
  useBuildSettings();
  wm.setDebugOutput(CO2_WIFI_DEBUG);

  wm.addParameter(&approvalCodeParam);
  wm.addParameter(&serverParam);
  wm.addParameter(&useWifiParam);
  wm.addParameter(&tempOffsetBMEParam);
  wm.addParameter(&calibrateNowParam);

  wm.setSaveParamsCallback(saveParams);
  wm.setWebServerCallback(blockFirmwareUpload);
  std::vector<const char *> menu = {"wifi", "info", "param", "sep", "restart", "exit"};
  wm.setMenu(menu);

  wm.setConnectTimeout(10);
  wm.setConfigPortalTimeout(120);

  wm.setClass("invert");
  wm.setHostname((deviceName + chipId).c_str());
  if (settings.useWifi)
  {
    wm.setEnableConfigPortal(false);
    isWiFiOK = wm.autoConnect();
    // Open the setup hotspot only for the first setup, not every time the Wi-Fi is down
    if (!isWiFiOK && !wm.getWiFiIsSaved())
    {
      isWiFiOK = startSetupHotspot();
    }
  }
}

/**
 * Restores the connection to the Wi-Fi while the measurements go on
 */
void keepConnected()
{
  if (!settings.useWifi || millis() - reconnectTimer < RECONNECT_INTERVAL)
  {
    return;
  }
  isWiFiOK = WiFi.status() == WL_CONNECTED;
  if (!isWiFiOK)
  {
    // The ESP32 itself gives up after some errors and doesn't try at all once the setup hotspot was open
    Serial.println("Reconnecting to Wi-Fi ...");
    WiFi.reconnect();
  }
  reconnectTimer = millis(); // only now, because an attempt can take longer than the interval
}

void requestSetupHotspot()
{
  shouldShowPortal = true;
}

void setup()
{
  Serial.begin(115200);
  setChipId();
  calibration.begin();
  settings.load();

  setupWifi();

  pinMode(START_SETUP_PIN, INPUT_PULLUP);
  attachInterrupt(START_SETUP_PIN, requestSetupHotspot, FALLING);

  mySerial.begin(BAUDRATE, SERIAL_8N1, RX_PIN, TX_PIN);
  setupMHZ19();

  initFastLED();

  if (!bme.begin(0x76, &Wire))
  {
    bmeOK = false;
    Serial.println("Could not find a valid BME280 sensor, check wiring!");
  }
  else
  {
    bmeOK = true;
    bme.setSampling(Adafruit_BME280::MODE_NORMAL,
                    Adafruit_BME280::SAMPLING_X1, // temperature
                    Adafruit_BME280::SAMPLING_X1, // pressure
                    Adafruit_BME280::SAMPLING_X1, // humidity
                    Adafruit_BME280::FILTER_OFF);

    bme.setTemperatureCompensation(settings.temperatureOffset);
  }

  measure();
}

void loop()
{
  if (millis() - getDataTimer > MEASUREMENT_INTERVAL)
  {
    isWiFiOK = WiFi.status() == WL_CONNECTED;
    measure();
    getDataTimer = millis();
  }
  if (millis() - sendTimer > SEND_INTERVAL)
  {
    sendTimer = millis();
    sendReading();
  }
  if (millis() - getBlinkTimer > 500)
  {
    MHZ19OK = myMHZ19.errorCode == RESULT_OK;
    if (!MHZ19OK)
    {
      if (leds[4] == green[0])
      {
        setPixel(4, red[0]);
      }
      else
      {
        setPixel(4, green[0]);
      }
    }
    if (!bmeOK)
    {
      if (leds[2] == green[0])
      {
        setPixel(2, red[0]);
      }
      else
      {
        setPixel(2, green[0]);
      }
    }
    FastLED.show();
    getBlinkTimer = millis();
  }
  if (shouldShowPortal)
  {
    wm.setConfigPortalTimeout(300); // someone wants to change something, so wait longer than after the start
    isWiFiOK = startSetupHotspot();
    shouldShowPortal = false; // it is closed again
    // What was measured before is too old to be sent now
    for (Average *average : {&averageCO2, &averageTemperature, &averageHumidity, &averagePressure})
    {
      average->take();
    }
  }
  if (shouldCalibrate)
  {
    shouldCalibrate = false; // also without the sensor: the air may be a different one when it is back
    if (isMHZ19SetUp)
    {
      Serial.println("Calibrating...");
      myMHZ19.calibrate();
      calibration.forgetReadings();
    }
    else
    {
      Serial.println("Not calibrating, the MH-Z19 doesn't answer");
    }
  }
  keepConnected();
  // Last resort in case something hangs that keepConnected() can't repair
  if (settings.useWifi && !settings.server().isEmpty() && millis() - lastServerAnswerTimer > RESTART_WITHOUT_SERVER)
  {
    ESP.restart();
  }
}
