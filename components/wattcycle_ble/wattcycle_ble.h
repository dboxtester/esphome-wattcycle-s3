#pragma once

#include "esphome/core/component.h"
#include "esphome/components/ble_client/ble_client.h"
#include "esphome/components/sensor/sensor.h"
#include "esphome/components/binary_sensor/binary_sensor.h"
#include "esphome/components/text_sensor/text_sensor.h"

#include <cstdint>
#include <string>

namespace esphome {
namespace wattcycle_ble {

class WattcycleBLE : public Component, public ble_client::BLEClientNode {
 public:
  void setup() override;

  void set_voltage_sensor(sensor::Sensor *s) { voltage_sensor_ = s; }
  void set_current_sensor(sensor::Sensor *s) { current_sensor_ = s; }
  void set_power_sensor(sensor::Sensor *s) { power_sensor_ = s; }
  void set_battery_level_sensor(sensor::Sensor *s) { battery_level_sensor_ = s; }
  void set_cycles_sensor(sensor::Sensor *s) { cycles_sensor_ = s; }
  void set_nominal_capacity_sensor(sensor::Sensor *s) { nominal_capacity_sensor_ = s; }
  void set_cycle_charge_sensor(sensor::Sensor *s) { cycle_charge_sensor_ = s; }
  void set_battery_health_sensor(sensor::Sensor *s) { battery_health_sensor_ = s; }
  void set_cell_delta_sensor(sensor::Sensor *s) { cell_delta_sensor_ = s; }
  void set_problem_code_sensor(sensor::Sensor *s) { problem_code_sensor_ = s; }
  void set_problem_text_sensor(text_sensor::TextSensor *s) { problem_text_sensor_ = s; }

  void set_cell_voltage_1_sensor(sensor::Sensor *s) { cell_voltage_1_sensor_ = s; }
  void set_cell_voltage_2_sensor(sensor::Sensor *s) { cell_voltage_2_sensor_ = s; }
  void set_cell_voltage_3_sensor(sensor::Sensor *s) { cell_voltage_3_sensor_ = s; }
  void set_cell_voltage_4_sensor(sensor::Sensor *s) { cell_voltage_4_sensor_ = s; }

  void set_temperature_1_sensor(sensor::Sensor *s) { temperature_1_sensor_ = s; }
  void set_temperature_2_sensor(sensor::Sensor *s) { temperature_2_sensor_ = s; }
  void set_temperature_3_sensor(sensor::Sensor *s) { temperature_3_sensor_ = s; }
  void set_temperature_4_sensor(sensor::Sensor *s) { temperature_4_sensor_ = s; }

  void set_charge_mosfet_binary_sensor(binary_sensor::BinarySensor *s) { charge_mosfet_binary_sensor_ = s; }
  void set_discharge_mosfet_binary_sensor(binary_sensor::BinarySensor *s) { discharge_mosfet_binary_sensor_ = s; }

  void set_device_name(const std::string &name) { device_name_ = name; }
  void set_update_interval(uint32_t interval) { update_interval_ms_ = interval; }
  void set_initial_delay(uint32_t delay) { initial_delay_ms_ = delay; }

  void gattc_event_handler(esp_gattc_cb_event_t event, esp_gatt_if_t gattc_if, esp_ble_gattc_cb_param_t *param) override;

 protected:
  enum class Phase : uint8_t {
    IDLE, WAIT_HILINK_WRITE, WAIT_UNLOCK_READ, WAIT_NOTIFY_REG, WAIT_CCCD_WRITE,
    WAIT_92_WRITE, WAIT_92_REPLY, WAIT_8C_WRITE, WAIT_8C_REPLY, WAIT_8D_WRITE, WAIT_8D_REPLY, DONE
  };

  void write_(uint16_t handle, const uint8_t *data, uint16_t len, const char *label);
  void send_92_();
  void send_8c_();
  void send_8d_();
  void set_phase_(Phase phase);
  void schedule_poll_(uint32_t delay_ms);
  void decode_();

  std::string device_name_;
  uint32_t update_interval_ms_{30000};
  uint32_t initial_delay_ms_{0};

  Phase phase_{Phase::IDLE};
  uint16_t unlock_handle_{0};
  uint16_t notify_handle_{0};
  uint16_t command_handle_{0};

  uint8_t data_8c_[128]{};
  uint16_t data_8c_len_{0};
  uint8_t data_8d_[128]{};
  uint16_t data_8d_len_{0};

  sensor::Sensor *voltage_sensor_{nullptr};
  sensor::Sensor *current_sensor_{nullptr};
  sensor::Sensor *power_sensor_{nullptr};
  sensor::Sensor *battery_level_sensor_{nullptr};
  sensor::Sensor *cycles_sensor_{nullptr};
  sensor::Sensor *nominal_capacity_sensor_{nullptr};
  sensor::Sensor *cycle_charge_sensor_{nullptr};
  sensor::Sensor *battery_health_sensor_{nullptr};
  sensor::Sensor *cell_delta_sensor_{nullptr};
  sensor::Sensor *problem_code_sensor_{nullptr};
  text_sensor::TextSensor *problem_text_sensor_{nullptr};

  sensor::Sensor *cell_voltage_1_sensor_{nullptr};
  sensor::Sensor *cell_voltage_2_sensor_{nullptr};
  sensor::Sensor *cell_voltage_3_sensor_{nullptr};
  sensor::Sensor *cell_voltage_4_sensor_{nullptr};

  sensor::Sensor *temperature_1_sensor_{nullptr};
  sensor::Sensor *temperature_2_sensor_{nullptr};
  sensor::Sensor *temperature_3_sensor_{nullptr};
  sensor::Sensor *temperature_4_sensor_{nullptr};

  binary_sensor::BinarySensor *charge_mosfet_binary_sensor_{nullptr};
  binary_sensor::BinarySensor *discharge_mosfet_binary_sensor_{nullptr};
};

}  // namespace wattcycle_ble
}  // namespace esphome
