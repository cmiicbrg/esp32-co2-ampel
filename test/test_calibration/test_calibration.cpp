#include <unity.h>

#include "Calibration.h"
#include "recordings.h"

namespace
{
const uint32_t SECOND = 1000;
const uint32_t MINUTE = 60 * SECOND;
const int ROOM_TEMP = 35;

Calibration::State state;
uint32_t now;

// A device that takes a reading every 12 seconds
struct Device
{
  Calibration calibration{state};
  bool confirmsCalibration = true;
  int tooLow = 0;
  int tooHigh = 0;

  Device() { calibration.begin(); }

  Calibration::Action read(int ppm, int temp = ROOM_TEMP)
  {
    now += 12 * SECOND;
    const Calibration::Action action = calibration.update(now, ppm, temp);
    tooLow += action == Calibration::TOO_LOW;
    tooHigh += action == Calibration::TOO_HIGH;
    if (action != Calibration::NONE && confirmsCalibration)
    {
      calibration.calibrated(action);
    }
    return action;
  }

  void readFor(uint32_t minutes, int ppm, int temp = ROOM_TEMP)
  {
    for (uint32_t i = 0; i < minutes * 5; i++)
    {
      read(ppm, temp);
    }
  }

  void readChanging(uint32_t minutes, int from, int to)
  {
    const int count = minutes * 5;
    for (int i = 0; i < count; i++)
    {
      read(from + (to - from) * i / count);
    }
  }

  template <int N>
  void replay(const Reading (&recording)[N])
  {
    for (const Reading &reading : recording)
    {
      readFor(1, reading.ppm, reading.temp);
    }
  }

  void assertCalibrations(int expectedTooLow, int expectedTooHigh)
  {
    TEST_ASSERT_EQUAL_MESSAGE(expectedTooLow, tooLow, "too low");
    TEST_ASSERT_EQUAL_MESSAGE(expectedTooHigh, tooHigh, "too high");
  }
};
}

void setUp()
{
  state = Calibration::State();
  now = 0;
}

void tearDown() {}

// --- recordings from a real device ---

void test_airing_after_a_lesson_is_no_reason_to_calibrate()
{
  Device device;
  device.readFor(19 * 60, 410);
  device.replay(AIRING_AFTER_LESSON);
  device.assertCalibrations(0, 0);
}

void test_sun_on_the_sensor_is_no_reason_to_calibrate()
{
  Device device;
  device.replay(SUN_ON_SENSOR);
  device.readFor(40, 303, 38); // the sun stays for a while
  device.assertCalibrations(0, 0);
}

void test_cold_air_on_the_sensor_is_no_reason_to_calibrate()
{
  Device device;
  device.replay(COLD_AIRING);
  device.readFor(40, 280, 31); // the windows stay open for a while
  device.assertCalibrations(0, 0);
}

void test_steady_value_far_above_the_lowest_one_is_no_reason_to_calibrate()
{
  Device device;
  device.readFor(19 * 60, 404, 36);
  device.replay(AFTERNOON_PLATEAU);
  device.readFor(60, 811, 36);
  device.assertCalibrations(0, 0);
}

void test_empty_room_that_reads_too_high_is_calibrated_once()
{
  Device device;
  device.readFor(17 * 60, 560, 36);
  device.assertCalibrations(0, 0);
  device.replay(EMPTY_ROOM_TOO_HIGH);
  device.assertCalibrations(0, 1);
}

// --- too low ---

void test_below_400_is_calibrated_after_an_hour()
{
  Device device;
  device.readFor(59, 380);
  device.assertCalibrations(0, 0);
  device.readFor(2, 380);
  device.assertCalibrations(1, 0);
}

void test_below_400_is_calibrated_while_the_value_is_still_falling()
{
  Device device;
  device.readFor(60, 420);
  device.readChanging(60, 399, 300);
  device.assertCalibrations(1, 0);
}

void test_short_dip_below_400_is_ignored()
{
  Device device;
  device.readFor(120, 405);
  device.readFor(20, 380);
  device.readFor(120, 405);
  device.assertCalibrations(0, 0);
}

void test_reading_of_zero_counts_as_too_low()
{
  Device device;
  device.readFor(61, 0);
  device.assertCalibrations(1, 0);
}

void test_above_400_at_the_moment_is_not_calibrated_as_too_low()
{
  Device device;
  device.readFor(59, 380);
  for (int i = 0; i < 4; i++)
  {
    device.read(380);
  }
  device.read(800); // the average of the last 5 minutes is still below 400
  device.assertCalibrations(0, 0);
}

void test_exactly_400_is_fine()
{
  Device device;
  device.readFor(24 * 60, 400);
  device.assertCalibrations(0, 0);
}

// --- too high ---

void test_small_deviation_is_not_worth_a_calibration()
{
  Device device;
  device.readFor(24 * 60, 420);
  device.assertCalibrations(0, 0);
}

void test_sudden_change_is_not_calibrated_as_too_high()
{
  Device device;
  device.readFor(18 * 60 - 1, 560);
  for (int i = 0; i < 4; i++)
  {
    device.read(560);
  }
  device.read(800); // changes the average of the last 5 minutes by less than 10
  device.assertCalibrations(0, 0);
}

void test_small_deviation_at_the_moment_is_not_worth_a_calibration()
{
  Device device;
  device.readFor(18 * 60 - 1, 425);
  for (int i = 0; i < 4; i++)
  {
    device.read(425);
  }
  device.read(420);
  device.assertCalibrations(0, 0);
}

void test_value_that_is_still_falling_is_not_outdoor_air()
{
  Device device;
  device.readChanging(24 * 60, 1400, 500); // 37 ppm per hour
  device.assertCalibrations(0, 0);
}

void test_sensor_that_drifts_upwards_is_calibrated_on_school_days()
{
  Device device;
  int offset = 0;
  for (int day = 0; day < 5; day++)
  {
    device.readFor(9 * 60, 410 + offset); // night
    device.readChanging(6 * 60, 600 + offset, 1500 + offset);
    device.readChanging(9 * 60, 1500 + offset, 420 + offset);
    offset += 60;
    if (device.tooHigh > 0)
    {
      break;
    }
  }
  device.assertCalibrations(0, 1);
}

void test_history_starts_again_after_a_calibration()
{
  Device device;
  device.readFor(19 * 60, 560);
  device.assertCalibrations(0, 1);
  device.readFor(16 * 60, 500); // nothing to compare it to yet
  device.assertCalibrations(0, 1);
  device.readFor(3 * 60, 500);
  device.assertCalibrations(0, 2);
}

void test_manual_calibration_clears_the_history()
{
  Device device;
  device.readFor(17 * 60, 560);
  device.calibration.forgetReadings();
  device.readFor(17 * 60, 560);
  device.assertCalibrations(0, 0);
}

void test_calibration_is_repeated_if_the_sensor_does_not_confirm_it()
{
  Device device;
  device.confirmsCalibration = false;
  device.readFor(18 * 60, 560);
  device.assertCalibrations(0, 1);
  TEST_ASSERT_EQUAL(0, device.calibration.tooHighCount());
  device.confirmsCalibration = true;
  device.readFor(5, 560);
  device.assertCalibrations(0, 2);
  TEST_ASSERT_EQUAL(1, device.calibration.tooHighCount());
}

// --- restarts and gaps ---

void test_history_survives_hourly_restarts()
{
  int tooHigh = 0;
  for (int hour = 0; hour < 19; hour++)
  {
    now = 0; // millis() starts again
    Device device;
    device.readFor(60, 560);
    tooHigh += device.tooHigh;
  }
  TEST_ASSERT_EQUAL(1, tooHigh);
}

void test_counters_survive_a_restart()
{
  Device device;
  device.readFor(61, 380);
  Device restarted;
  TEST_ASSERT_EQUAL(1, restarted.calibration.tooLowCount());
  TEST_ASSERT_EQUAL(0, restarted.calibration.tooHighCount());
}

void test_random_memory_after_a_power_cut_is_discarded()
{
  Device device;
  device.readFor(17 * 60, 560);
  state.hourLowest[3] ^= 1;
  Device restarted;
  TEST_ASSERT_EQUAL(0, state.hours);
  restarted.readFor(17 * 60, 560);
  restarted.assertCalibrations(0, 0);
}

void test_hour_starts_again_after_a_gap()
{
  Device device;
  device.readFor(50, 380);
  now += 30 * MINUTE;
  device.readFor(50, 380);
  device.assertCalibrations(0, 0);
  device.readFor(15, 380);
  device.assertCalibrations(1, 0);
}

void test_history_starts_again_after_a_gap()
{
  Device device;
  device.readFor(17 * 60, 560);
  now += 24 * 60 * MINUTE;
  device.readFor(17 * 60, 560);
  device.assertCalibrations(0, 0);
}

void test_overflow_of_millis_does_not_matter()
{
  now = UINT32_MAX - 30 * MINUTE;
  Device device;
  device.readFor(61, 380);
  device.assertCalibrations(1, 0);
}

int main()
{
  UNITY_BEGIN();
  RUN_TEST(test_airing_after_a_lesson_is_no_reason_to_calibrate);
  RUN_TEST(test_sun_on_the_sensor_is_no_reason_to_calibrate);
  RUN_TEST(test_cold_air_on_the_sensor_is_no_reason_to_calibrate);
  RUN_TEST(test_steady_value_far_above_the_lowest_one_is_no_reason_to_calibrate);
  RUN_TEST(test_empty_room_that_reads_too_high_is_calibrated_once);
  RUN_TEST(test_below_400_is_calibrated_after_an_hour);
  RUN_TEST(test_below_400_is_calibrated_while_the_value_is_still_falling);
  RUN_TEST(test_short_dip_below_400_is_ignored);
  RUN_TEST(test_reading_of_zero_counts_as_too_low);
  RUN_TEST(test_above_400_at_the_moment_is_not_calibrated_as_too_low);
  RUN_TEST(test_exactly_400_is_fine);
  RUN_TEST(test_small_deviation_is_not_worth_a_calibration);
  RUN_TEST(test_sudden_change_is_not_calibrated_as_too_high);
  RUN_TEST(test_small_deviation_at_the_moment_is_not_worth_a_calibration);
  RUN_TEST(test_value_that_is_still_falling_is_not_outdoor_air);
  RUN_TEST(test_sensor_that_drifts_upwards_is_calibrated_on_school_days);
  RUN_TEST(test_history_starts_again_after_a_calibration);
  RUN_TEST(test_manual_calibration_clears_the_history);
  RUN_TEST(test_calibration_is_repeated_if_the_sensor_does_not_confirm_it);
  RUN_TEST(test_history_survives_hourly_restarts);
  RUN_TEST(test_counters_survive_a_restart);
  RUN_TEST(test_random_memory_after_a_power_cut_is_discarded);
  RUN_TEST(test_hour_starts_again_after_a_gap);
  RUN_TEST(test_history_starts_again_after_a_gap);
  RUN_TEST(test_overflow_of_millis_does_not_matter);
  return UNITY_END();
}
