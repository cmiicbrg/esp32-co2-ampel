#include <math.h>
#include <unity.h>

#include "Average.h"

void setUp() {}
void tearDown() {}

void test_average_starts_again_after_it_was_taken()
{
  Average average(0, 40000);
  average.add(800);
  average.add(810);
  average.add(840);
  TEST_ASSERT_EQUAL_FLOAT(816.6667f, average.take());
  TEST_ASSERT_TRUE(average.isEmpty());
  average.add(500);
  TEST_ASSERT_EQUAL_FLOAT(500, average.take());
}

void test_impossible_values_are_left_out()
{
  Average average(-50, 100);
  average.add(NAN);
  average.add(-140.5f);
  average.add(INFINITY);
  TEST_ASSERT_TRUE(average.isEmpty());
  average.add(-50);
  average.add(100);
  average.add(101);
  TEST_ASSERT_EQUAL_FLOAT(25, average.take());
}

int main()
{
  UNITY_BEGIN();
  RUN_TEST(test_average_starts_again_after_it_was_taken);
  RUN_TEST(test_impossible_values_are_left_out);
  return UNITY_END();
}
