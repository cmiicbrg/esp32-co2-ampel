#pragma once

#include <stdint.h>

/*
 * Decides when the CO2 sensor (MH-Z19) should be calibrated.
 *
 * Calibrating tells the sensor that the air it measures right now has 400 ppm.
 * That is only true for outdoor air, so the moment matters. The sensor has to
 * be calibrated if it shows
 *  - less than 400 ppm for half an hour and right now. There is no air with less
 *    CO2, so this never corrects too much, whatever the CO2 value does.
 *  - clearly more than 400 ppm, but the value did not change for an hour and is
 *    about the lowest of the last 18 hours. Then the room is empty and aired
 *    out, so this is outdoor air. A value that is still falling is not.
 *
 * Both only count while the temperature of the sensor is steady. When it
 * changes quickly (sun, cold air from a window), the readings are off for a
 * while, and calibrating then makes them wrong afterwards.
 */
class Calibration
{
public:
  enum Action : uint8_t
  {
    NONE,
    TOO_LOW, // calibrate, the sensor shows less than outdoor air
    TOO_HIGH // calibrate, the sensor shows more than outdoor air
  };

  static const int WINDOW_BLOCKS = 12; // of 5 minutes each -> 1 hour
  // Long enough to always include the last night during the day. Not 24 hours:
  // the value of a sensor that drifts upwards is never the lowest of a full day.
  static const int HISTORY_HOURS = 18;

  // Everything that has to survive a restart. Plain data, so that it can be
  // kept in memory that is not cleared when the device restarts.
  struct State
  {
    uint32_t magic;

    // 5 minute block that is being measured
    uint32_t blockMs;
    uint32_t ppmSum;
    uint32_t samples;
    int16_t tempMin;
    int16_t tempMax;

    // the last hour in blocks
    int16_t blockPpm[WINDOW_BLOCKS];
    int16_t blockTempMin[WINDOW_BLOCKS];
    int16_t blockTempMax[WINDOW_BLOCKS];
    uint16_t blocks;
    uint16_t nextBlock;

    // lowest value of each of the last hours, and of the current one
    int16_t hourLowest[HISTORY_HOURS];
    uint16_t hours;
    uint16_t nextHour;
    int16_t currentLowest;
    uint16_t blocksInCurrentHour;

    // number of calibrations since the device was plugged in
    uint32_t tooLowCount;
    uint32_t tooHighCount;

    uint32_t checksum;
  };

  explicit Calibration(State &state) : state(state) {}

  // Continues with the given state, or starts from scratch if it is not valid
  void begin();

  // Takes a reading. If the result is not NONE, the sensor has to be calibrated
  // right away, and calibrated() to be called if that worked.
  Action update(uint32_t nowMs, int ppm, int sensorTemp);
  void calibrated(Action reason);

  // To be called when the sensor was calibrated for another reason. Values
  // from before a calibration cannot be compared to the ones after it.
  void forgetReadings();

  uint32_t tooLowCount() const { return state.tooLowCount; }
  uint32_t tooHighCount() const { return state.tooHighCount; }

private:
  void clearBlock();
  void finishBlock();
  bool isTemperatureSteady() const;
  bool isTooLow(int ppm) const;
  bool isTooHigh(int ppm) const;
  int lowestInHistory() const;
  Action decide(int ppm) const;
  uint32_t calculateChecksum() const;

  State &state;
  uint32_t lastUpdateMs = 0; // starts with the device, like millis()
};
