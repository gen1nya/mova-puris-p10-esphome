#include "puris_p10.h"

#include <cstring>

#include "driver/uart.h"
#include "esphome/components/wifi/wifi_component.h"
#include "esphome/core/hal.h"
#include "esphome/core/log.h"

namespace esphome::puris_p10 {

static constexpr const char *TAG = "puris_p10";
static constexpr const char *MODES[]{"Low", "Mid", "High", "Auto"};
static constexpr uart_port_t MCU_UART = UART_NUM_1;

void PurisFan::setup() {
  set_supported_preset_modes({MODES[0], MODES[1], MODES[2], MODES[3]});
  uart_config_t cfg{};
  cfg.baud_rate = 115200;
  cfg.data_bits = UART_DATA_8_BITS;
  cfg.parity = UART_PARITY_DISABLE;
  cfg.stop_bits = UART_STOP_BITS_1;
  cfg.flow_ctrl = UART_HW_FLOWCTRL_DISABLE;
  cfg.source_clk = UART_SCLK_DEFAULT;
  auto err = uart_param_config(MCU_UART, &cfg);
  if (err == ESP_OK) err = uart_set_pin(MCU_UART, 6, 5, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);
  if (err == ESP_OK) err = uart_driver_install(MCU_UART, 2048, 0, 0, nullptr, 0);
  if (err != ESP_OK) {
    ESP_LOGE(TAG, "UART1 setup failed: %s", esp_err_to_name(err));
    mark_failed();
  }
}

void PurisFan::loop() {
  uint8_t bytes[128];
  const int count = uart_read_bytes(MCU_UART, bytes, sizeof(bytes), 0);
  const uint32_t now = millis();
  for (int i = 0; i < count; ++i) receive(bytes[i], now);
}

fan::FanTraits PurisFan::get_traits() {
  fan::FanTraits traits;
  wire_preset_modes_(traits);
  return traits;
}

void PurisFan::control(const fan::FanCall &call) {
  const auto power = call.get_state();
  if (power.has_value() && !request_power(*power, millis()))
    ESP_LOGW(TAG, "Power request dropped: no recent MCU poll");
  if (call.has_preset_mode()) {
    for (size_t i = 0; i < 4; ++i) {
      if (std::strcmp(call.get_preset_mode(), MODES[i]) == 0) {
        if (!request_mode(i + 1, millis())) ESP_LOGW(TAG, "Mode request dropped: no recent MCU poll");
        break;
      }
    }
  }
}

void PurisFan::transmit(const uint8_t *frame, size_t size) {
  if (uart_write_bytes(MCU_UART, frame, size) != int(size)) ESP_LOGW(TAG, "Incomplete UART write");
}

int8_t PurisFan::signal_strength() {
  auto *wifi = wifi::global_wifi_component;
  return wifi != nullptr && wifi->is_connected() ? wifi->wifi_rssi() : 0;
}

void PurisFan::property(uint8_t service, uint8_t id, uint16_t value) {
  if (service == 1 && id == 1 && value <= 1) {
    changed_ |= !power_known_ || state != bool(value);
    power_known_ = true;
    state = value;
  } else if (service == 1 && id == 4 && value >= 1 && value <= 4) {
    changed_ |= set_preset_mode_(MODES[value - 1]);
  } else if (service == 2) {
    auto *sensor = id == 2 ? raw_ : id == 21 ? level_ : nullptr;
    if (sensor && sensor->state != value) sensor->publish_state(value);
  }
}

void PurisFan::end_report() {
  if (changed_ && power_known_) {
    publish_state();
    changed_ = false;
  }
}

}  // namespace esphome::puris_p10
