// Battery level for the T-Display-S3 (single LiPo cell)
#pragma once
#include <stdint.h>

#define PIN_BAT_VOLT 4            // Battery voltage through a 2:1 divider
#define BATTERY_USB_MV 4300       // Above any LiPo voltage, so no battery is fitted
#define BATTERY_CHECK_MS 10000

struct BatteryPoint {
  uint16_t mv;
  uint8_t percent;
};

// Typical LiPo discharge curve
const BatteryPoint batteryCurve[] = {
  {3300, 0},  {3600, 10}, {3700, 20}, {3750, 30}, {3790, 40}, {3830, 50},
  {3870, 60}, {3920, 70}, {3980, 80}, {4060, 90}, {4150, 100},
};
const int batteryCurveSize = sizeof(batteryCurve) / sizeof(BatteryPoint);

// Estimate charge from voltage, to the nearest 5% as it is only approximate
inline int batteryPercent(int mv) {
  if (mv <= batteryCurve[0].mv) return 0;
  for (int i = 1; i < batteryCurveSize; i++) {
    const BatteryPoint &low = batteryCurve[i - 1], &high = batteryCurve[i];
    if (mv < high.mv) {
      int percent = low.percent + (mv - low.mv) * (high.percent - low.percent) / (high.mv - low.mv);
      return (percent + 2) / 5 * 5;
    }
  }
  return 100;
}

// Average several readings, as single ADC readings are noisy
inline int readBatteryMv() {
  const int samples = 16;
  uint32_t total = 0;
  for (int i = 0; i < samples; i++) total += analogReadMilliVolts(PIN_BAT_VOLT);
  return total * 2 / samples;
}
