# CO<sub>2</sub> Indicator Light

## Hardware

* ESP32 Development Board
* MH-Z19B or MH-Z19C (400-5000ppm) Infrared CO<sub>2</sub> Module (needs calibration!!!)
* BME280 3.3V Temperature Humidity Barometric Pressure Sensor Module
* WS2811 Full Color LED Pixel Lights 5V (usually logic level is 5 V but work with ESP32 3.3 V, see [notes](docs/WS2811LEDStrings.md)
* Fully 3D-Printed Case

You should be able to do a build for around USD 22,00

## Software 

* The software should work with or wihout WIFi
* If no WIFI is available, you can still query the measurements over Bluetooth
* Using 8 LEDs Color/Lighting scheme will be as follows
  * Temperature (b ... blue, c ... cyan, g ... green, r ... red), there are a litte more shades, but overall lighting is as follows:

    | °C | LED 1 | LED 2 | LED 3 | LED 4 |
    | :-: | :-: | :-: | :-: | :-: |
    | < 19 | b | c | g | |
    | < 22 | | c | g | |
    | < 25 | | | g | |
    | >=25 | | | g | r |

  * CO<sub>2</sub> ppm (g ... green, y ... yellow, o ... orange, r ... red), there are a litte more shades, but overall lighting is as follows:

    | ppm | LED 5 | LED 6 | LED 7 | LED 8 |
    | :-: | :-: | :-: | :-: | :-: |
    | < 800 | g | | | |
    | < 1400 | g | y | | |
    | < 2000 | g | y | o | |
    | < 2600 | g | y | o | r |
    | >= 3000 | g | r | r | r |

  So LED 3 and 8 can be seen as indicator for proper cabling/powering of the LEDs.
  800 ppm is some target referred to in some publications, for classroom-settings this is rather hard to achieve.
* Use a Bluetooth client like NRF Connect to connect. CO<sub>2</sub> ppm will be the only characteristic available right now.

## Wi-Fi
* As long as no Wi-Fi is saved, the device opens its setup hotspot each time it is powered on. It closes after two minutes in which nobody opens a page.
* After that the hotspot only opens if you press the BOOT button (GPIO 0) while the device is running. It closes after five minutes in which nobody opens a page.
* The hotspot always closes after 15 minutes. While it is open, the device is disconnected from the Wi-Fi and doesn't measure. If you need more time, press the BOOT button again.
* The hotspot is called `CO2 Ampel <number>` and its password is `pass<number>`, so anyone nearby can use it while it is open. They can change the settings, but they can't see the saved passwords. If you change the InfluxDB URL, you have to enter the token again.
* If the Wi-Fi or InfluxDB is not available, the device keeps measuring and tries to connect again every minute. If InfluxDB is configured but nothing could be sent to it for 24 hours, the device restarts.

## Config 
If you want to configure initial WIFI and InfluxDB you may want to set following environment variables:
- WIFI_SSID - WIFI access point name
- WIFI_PASS - WIFI password
- INFLUXDB_URL - URL of your Influx-DB
- INFLUXDB_DB_NAME - Name of the Influx DB to write to

If you don't set the vars, WIFI or INFLUX DB client will fail gracefully and you will still be able to get a reading using the LEDs or Bluetooth

## Calibration
The MH-Z19 drifts, so the device calibrates it automatically. Calibrating tells the sensor that the current air has 400 ppm, like outdoor air. This happens when the sensor shows
- less than 400 ppm for half an hour, or
- more than 420 ppm, but the value has been steady for an hour and is about the lowest of the last 18 hours. Then the room is empty and aired out.

Both only count while the temperature of the sensor is steady, because sun or cold air on the sensor changes its readings for a while.

This works best if the device is always powered and the room is empty and aired out at least once a day. Without power it forgets the last 18 hours and starts again. The InfluxDB fields `calibrationsTooLow` and `calibrationsTooHigh` count the calibrations since the device was plugged in.

You can test the rules without a device: `pio test -e native` (needs g++).

## Wiring
For 38 Pin ESP32 see [docs/wiring38.md](docs/wiring38.md)