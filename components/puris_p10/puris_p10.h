#pragma once

#include "esphome/components/fan/fan.h"
#include "esphome/components/sensor/sensor.h"
#include "esphome/core/component.h"
#include "protocol.h"

namespace esphome::puris_p10 {

class PurisFan : public Component, public fan::Fan, private Protocol {
 public:
  void setup() override;
  void loop() override;
  fan::FanTraits get_traits() override;
  void set_air_sensors(sensor::Sensor *level, sensor::Sensor *raw) {
    level_ = level;
    raw_ = raw;
  }

 protected:
  void control(const fan::FanCall &call) override;
  void transmit(const uint8_t *frame, size_t size) override;
  int8_t signal_strength() override;
  void property(uint8_t service, uint8_t id, uint16_t value) override;
  void end_report() override;

  sensor::Sensor *level_{nullptr};
  sensor::Sensor *raw_{nullptr};
  bool power_known_{false};
  bool changed_{false};
};

}  // namespace esphome::puris_p10
