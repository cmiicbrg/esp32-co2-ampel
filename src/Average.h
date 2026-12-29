#pragma once

/**
 * Average of what a sensor measured since it was last asked for.
 *
 * Leaves out values that are not possible, such as those of a sensor that was
 * unplugged: the server refuses a reading with one of them as a whole.
 */
class Average
{
public:
  Average(float min, float max) : min(min), max(max) {}

  void add(float value)
  {
    if (value >= min && value <= max) // also false for NaN
    {
      sum += value;
      count++;
    }
  }

  bool isEmpty() const { return count == 0; }

  // Starts again from the beginning
  double take()
  {
    const double average = count == 0 ? 0 : sum / count;
    sum = 0;
    count = 0;
    return average;
  }

private:
  const float min;
  const float max;
  double sum = 0;
  unsigned int count = 0;
};
