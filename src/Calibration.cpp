#include "Calibration.h"

#include <stddef.h>
#include <string.h>

namespace
{
const uint32_t STATE_MAGIC = 0xCA11B001; // change it when State changes
const uint32_t BLOCK_MS = 5 * 60 * 1000;
const uint32_t MAX_GAP_MS = 10 * 60 * 1000;

const int CALIBRATED_PPM = 400; // what the sensor shows after a calibration
const int TOO_LOW_BLOCKS = 6;   // of 5 minutes each -> half an hour
const int TOO_HIGH_PPM = 420;   // smaller deviations are not worth a calibration
const int STEADY_PPM = 10;      // largest change in an hour for an aired out room
const int ABOUT_LOWEST_PPM = 50;
const int STEADY_TEMP = 1; // the sensor reports whole degrees

const int16_t NO_VALUE = INT16_MAX;
}

void Calibration::begin()
{
  lastUpdateMs = 0;
  if (state.magic != STATE_MAGIC || state.checksum != calculateChecksum())
  {
    memset(&state, 0, sizeof(state));
    state.magic = STATE_MAGIC;
    forgetReadings();
  }
}

Calibration::Action Calibration::update(uint32_t nowMs, int ppm, int sensorTemp)
{
  const uint32_t elapsed = nowMs - lastUpdateMs;
  lastUpdateMs = nowMs;

  if (elapsed > MAX_GAP_MS)
  {
    // Nobody knows what happened in between
    forgetReadings();
  }
  else
  {
    state.blockMs += elapsed;
  }

  state.ppmSum += ppm > 0 ? ppm : 0;
  state.samples++;
  if (state.samples == 1 || sensorTemp < state.tempMin)
  {
    state.tempMin = sensorTemp;
  }
  if (state.samples == 1 || sensorTemp > state.tempMax)
  {
    state.tempMax = sensorTemp;
  }

  Action action = NONE;
  if (state.blockMs >= BLOCK_MS)
  {
    finishBlock();
    action = decide(ppm);
  }
  state.checksum = calculateChecksum();
  return action;
}

void Calibration::calibrated(Action reason)
{
  (reason == TOO_LOW ? state.tooLowCount : state.tooHighCount)++;
  forgetReadings();
}

void Calibration::forgetReadings()
{
  clearBlock();
  state.blocks = 0;
  state.nextBlock = 0;
  state.hours = 0;
  state.nextHour = 0;
  state.currentLowest = NO_VALUE;
  state.blocksInCurrentHour = 0;
  state.checksum = calculateChecksum();
}

void Calibration::clearBlock()
{
  state.blockMs = 0;
  state.ppmSum = 0;
  state.samples = 0;
}

void Calibration::finishBlock()
{
  const int16_t average = state.ppmSum / state.samples;

  state.blockPpm[state.nextBlock] = average;
  state.blockTempMin[state.nextBlock] = state.tempMin;
  state.blockTempMax[state.nextBlock] = state.tempMax;
  state.nextBlock = (state.nextBlock + 1) % WINDOW_BLOCKS;
  if (state.blocks < WINDOW_BLOCKS)
  {
    state.blocks++;
  }
  clearBlock();

  if (average < state.currentLowest)
  {
    state.currentLowest = average;
  }
  state.blocksInCurrentHour++;
  if (state.blocksInCurrentHour == WINDOW_BLOCKS)
  {
    state.hourLowest[state.nextHour] = state.currentLowest;
    state.nextHour = (state.nextHour + 1) % HISTORY_HOURS;
    if (state.hours < HISTORY_HOURS)
    {
      state.hours++;
    }
    state.currentLowest = NO_VALUE;
    state.blocksInCurrentHour = 0;
  }
}

// Gets the latest reading too, because the sensor is calibrated to the air of
// this moment. The averages don't show it if someone has just come close.
Calibration::Action Calibration::decide(int ppm) const
{
  if (state.blocks < WINDOW_BLOCKS || !isTemperatureSteady())
  {
    return NONE;
  }
  if (isTooLow(ppm))
  {
    return TOO_LOW;
  }
  return isTooHigh(ppm) ? TOO_HIGH : NONE;
}

bool Calibration::isTemperatureSteady() const
{
  int lowest = state.blockTempMin[0];
  int highest = state.blockTempMax[0];
  for (int i = 1; i < WINDOW_BLOCKS; i++)
  {
    lowest = state.blockTempMin[i] < lowest ? state.blockTempMin[i] : lowest;
    highest = state.blockTempMax[i] > highest ? state.blockTempMax[i] : highest;
  }
  return highest - lowest <= STEADY_TEMP;
}

bool Calibration::isTooLow(int ppm) const
{
  if (ppm >= CALIBRATED_PPM)
  {
    return false;
  }
  for (int i = 1; i <= TOO_LOW_BLOCKS; i++)
  {
    if (state.blockPpm[(state.nextBlock + WINDOW_BLOCKS - i) % WINDOW_BLOCKS] >= CALIBRATED_PPM)
    {
      return false;
    }
  }
  return true;
}

bool Calibration::isTooHigh(int ppm) const
{
  int lowest = state.blockPpm[0];
  int highest = state.blockPpm[0];
  for (int i = 1; i < WINDOW_BLOCKS; i++)
  {
    lowest = state.blockPpm[i] < lowest ? state.blockPpm[i] : lowest;
    highest = state.blockPpm[i] > highest ? state.blockPpm[i] : highest;
  }
  return lowest > TOO_HIGH_PPM && highest - lowest <= STEADY_PPM &&
         ppm > TOO_HIGH_PPM && ppm >= lowest - STEADY_PPM && ppm <= highest + STEADY_PPM &&
         state.hours == HISTORY_HOURS && highest <= lowestInHistory() + ABOUT_LOWEST_PPM;
}

int Calibration::lowestInHistory() const
{
  int lowest = state.currentLowest;
  for (int i = 0; i < state.hours; i++)
  {
    lowest = state.hourLowest[i] < lowest ? state.hourLowest[i] : lowest;
  }
  return lowest;
}

uint32_t Calibration::calculateChecksum() const
{
  // FNV-1a over everything before the checksum
  const uint8_t *bytes = reinterpret_cast<const uint8_t *>(&state);
  uint32_t hash = 2166136261u;
  for (size_t i = 0; i < offsetof(State, checksum); i++)
  {
    hash = (hash ^ bytes[i]) * 16777619u;
  }
  return hash;
}
