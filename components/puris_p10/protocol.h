#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace esphome::puris_p10 {

// The MCU polls the bridge. RX is a byte stream; a command is only sent in
// response to a poll, never during setup or upon receiving an HA service call.
class Protocol {
 public:
  void receive(uint8_t byte, uint32_t now);
  bool request_power(bool power, uint32_t now);
  bool request_mode(uint8_t mode, uint32_t now);

 protected:
  virtual void transmit(const uint8_t *frame, size_t size) = 0;
  virtual int8_t signal_strength() = 0;
  virtual void property(uint8_t service, uint8_t id, uint16_t value) = 0;
  virtual void end_report() = 0;

 private:
  struct Command {
    uint8_t id;
    uint8_t value;
    uint32_t time;
  };
  bool enqueue(uint8_t id, uint8_t value, uint32_t now);
  void dispatch(uint8_t type, const uint8_t *data, size_t size, uint32_t now);
  void reply(uint8_t type, const uint8_t *data = nullptr, size_t size = 0);
  void heartbeat(uint32_t now);
  void fetch(uint32_t now);
  void reset_link();
  bool report(uint8_t type, const uint8_t *data, size_t size);
  std::array<uint8_t, 262> input_{};
  size_t used_{0};
  uint32_t last_byte_{0};
  std::array<Command, 2> queue_{};
  size_t queued_{0};
  Command inflight_{};
  bool polling_{false};
  uint32_t last_poll_{0};
  bool need_snapshot_{true};
  bool snapshot_sent_{false};
  uint32_t snapshot_time_{0};
};

}  // namespace esphome::puris_p10
