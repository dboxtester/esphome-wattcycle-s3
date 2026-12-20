#include "wattcycle_ble.h"

#include "esphome/core/log.h"

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <string>

namespace esphome {
namespace wattcycle_ble {

static const char *const TAG = "wattcycle_ble";
static constexpr uint32_t STEP_TIMEOUT_MS = 10000;

static uint16_t read_u16(const uint8_t *data, uint16_t pos) {
  return (static_cast<uint16_t>(data[pos]) << 8) |
         static_cast<uint16_t>(data[pos + 1]);
}

// TDT frames use CRC-16/MODBUS (poly 0xA001, init 0xFFFF),
// transmitted high byte first immediately before the 0x0D terminator.
static uint16_t crc16_modbus(const uint8_t *data, size_t len) {
  uint16_t crc = 0xFFFF;
  for (size_t i = 0; i < len; i++) {
    crc ^= data[i];
    for (uint8_t bit = 0; bit < 8; bit++) {
      crc = (crc & 0x0001) ? static_cast<uint16_t>((crc >> 1) ^ 0xA001) : crc >> 1;
    }
  }
  return crc;
}

static const char *validate_response_frame(
    const uint8_t *data, size_t len, uint8_t expected_command
) {
  if (len < 11) return "Rahmen kürzer als Mindestlänge";
  if (len > 128) return "Rahmen überschreitet den festen Empfangspuffer";
  if (data[0] != 0x7E) return "ungültiger Antwort-Header";
  if (data[1] != 0x00 && data[1] != 0x01 && data[1] != 0x04)
    return "unbekannte Protokollversion";
  if (data[2] != 0x01 || data[3] != 0x03) return "ungültige Protokollkennung";
  if (data[4] != 0x00) return "BMS meldet einen Fehler";
  if (data[5] != expected_command) return "unerwarteter Antwortbefehl";

  const size_t payload_len = read_u16(data, 6);
  if (payload_len + 11 != len) return "Rahmenlänge passt nicht zum Längenfeld";
  if (data[len - 1] != 0x0D) return "ungültiges Endbyte";

  const uint16_t expected_crc = crc16_modbus(data, len - 3);
  const uint16_t received_crc = read_u16(data, len - 3);
  if (received_crc != expected_crc) return "CRC-16/MODBUS stimmt nicht";

  return nullptr;
}

void WattcycleBLE::setup() {
  ESP_LOGI(
      TAG,
      "[%s] Protokollkomponente gestartet – Intervall: %lu ms, Startverzögerung: %lu ms",
      device_name_.c_str(),
      static_cast<unsigned long>(update_interval_ms_),
      static_cast<unsigned long>(initial_delay_ms_)
  );
}

void WattcycleBLE::set_phase_(Phase phase) {
  phase_ = phase;
  cancel_timeout("wattcycle_step");

  if (phase == Phase::IDLE || phase == Phase::DONE) return;

  set_timeout("wattcycle_step", STEP_TIMEOUT_MS, [this, phase]() {
    if (phase_ != phase) return;

    ESP_LOGW(
        TAG,
        "[%s] BLE-Protokollschritt nach %lu ms ohne Antwort – Verbindung wird neu gestartet",
        device_name_.c_str(),
        static_cast<unsigned long>(STEP_TIMEOUT_MS)
    );

    phase_ = Phase::IDLE;
    data_8c_len_ = 0;
    data_8d_len_ = 0;
    parent()->disconnect();
  });
}

void WattcycleBLE::write_(
    uint16_t handle,
    const uint8_t *data,
    uint16_t len,
    const char *label
) {
  ESP_LOGI(
      TAG,
      "[%s] Sende %s (%u Bytes)",
      device_name_.c_str(),
      label,
      len
  );

  esp_err_t err = esp_ble_gattc_write_char(
      parent()->get_gattc_if(),
      parent()->get_conn_id(),
      handle,
      len,
      const_cast<uint8_t *>(data),
      ESP_GATT_WRITE_TYPE_RSP,
      ESP_GATT_AUTH_REQ_NONE
  );

  if (err != ESP_OK) {
    ESP_LOGE(
        TAG,
        "[%s] %s: Schreibaufruf fehlgeschlagen: %d",
        device_name_.c_str(),
        label,
        err
    );
  }
}

void WattcycleBLE::send_92_() {
  static const uint8_t command[] = {
      0x1E, 0x00, 0x01, 0x03, 0x00, 0x92,
      0x00, 0x00, 0xB7, 0x24, 0x0D
  };

  set_phase_(Phase::WAIT_92_WRITE);
  write_(command_handle_, command, sizeof(command), "Befehl 0x92");
}

void WattcycleBLE::send_8c_() {
  static const uint8_t command[] = {
      0x1E, 0x00, 0x01, 0x03, 0x00, 0x8C,
      0x00, 0x00, 0xB1, 0x44, 0x0D
  };

  set_phase_(Phase::WAIT_8C_WRITE);
  write_(command_handle_, command, sizeof(command), "Befehl 0x8C");
}

void WattcycleBLE::send_8d_() {
  static const uint8_t command[] = {
      0x1E, 0x00, 0x01, 0x03, 0x00, 0x8D,
      0x00, 0x00, 0x71, 0x15, 0x0D
  };

  set_phase_(Phase::WAIT_8D_WRITE);
  write_(command_handle_, command, sizeof(command), "Befehl 0x8D");
}

void WattcycleBLE::schedule_poll_(uint32_t delay_ms) {
  set_timeout("wattcycle_poll", delay_ms, [this]() {
    if (phase_ != Phase::DONE) {
      ESP_LOGW(
          TAG,
          "[%s] Noch nicht abfragebereit – nächster Versuch in 1 Sekunde",
          device_name_.c_str()
      );

      schedule_poll_(1000);
      return;
    }

    ESP_LOGI(
        TAG,
        "[%s] Starte Messdatenabfrage",
        device_name_.c_str()
    );

    data_8c_len_ = 0;
    data_8d_len_ = 0;

    send_8c_();

    // Nächsten Start ab jetzt planen.
    // Sollte die laufende Abfrage länger dauern, wird sie nicht überholt.
    schedule_poll_(update_interval_ms_);
  });
}

void WattcycleBLE::decode_() {
  if (data_8c_len_ < 42 || data_8d_len_ < 25) {
    ESP_LOGE(
        TAG,
        "[%s] Messdaten unvollständig – Dekodierung abgebrochen",
        device_name_.c_str()
    );
    return;
  }

  const uint8_t cell_count = data_8c_[8];

  const uint16_t temp_count_pos = 8 + cell_count * 2 + 1;

  if (temp_count_pos >= data_8c_len_) {
    ESP_LOGE(
        TAG,
        "[%s] Ungültige Position der Temperaturdaten",
        device_name_.c_str()
    );
    return;
  }

  const uint8_t temp_count = data_8c_[temp_count_pos];

  if (cell_count == 0 || cell_count > 16 ||
      temp_count == 0 || temp_count > 16) {
    ESP_LOGE(
        TAG,
        "[%s] Ungültige Sensoranzahl: Zellen=%u Temperaturen=%u",
        device_name_.c_str(),
        cell_count,
        temp_count
    );
    return;
  }

  // Zellspannungen
  float cell_voltages[16]{};
  float min_cell = 100.0f;
  float max_cell = 0.0f;

  for (uint8_t i = 0; i < cell_count; i++) {
    const uint16_t raw = read_u16(data_8c_, 9 + i * 2);
    cell_voltages[i] = raw / 1000.0f;

    min_cell = std::min(min_cell, cell_voltages[i]);
    max_cell = std::max(max_cell, cell_voltages[i]);
  }

  const float delta_voltage = max_cell - min_cell;

  // Temperaturen
  const uint16_t temp_start = 8 + cell_count * 2 + 2;
  float temperatures[16]{};

  if (temp_start + temp_count * 2 > data_8c_len_) {
    ESP_LOGE(
        TAG,
        "[%s] Temperaturdaten unvollständig",
        device_name_.c_str()
    );
    return;
  }

  for (uint8_t i = 0; i < temp_count; i++) {
    const uint16_t raw = read_u16(data_8c_, temp_start + i * 2);
    temperatures[i] = (static_cast<float>(raw) - 2730.0f) / 10.0f;
  }

  // Weitere Messwerte aus 0x8C
  const uint8_t idx = cell_count + temp_count;
  const uint16_t field_start = 8 + idx * 2 + 2;

  if (field_start + 16 > data_8c_len_) {
    ESP_LOGE(
        TAG,
        "[%s] Zusätzliche Messwerte unvollständig",
        device_name_.c_str()
    );
    return;
  }

  const uint16_t raw_current = read_u16(data_8c_, field_start);

  const float current =
      static_cast<float>(raw_current & 0x3FFF) / 10.0f *
      ((raw_current & 0x8000) ? -1.0f : 1.0f);

  const float voltage =
      read_u16(data_8c_, field_start + 2) / 100.0f;

  const float cycle_charge =
      read_u16(data_8c_, field_start + 4) / 10.0f;

  const uint16_t cycles =
      read_u16(data_8c_, field_start + 8);

  const float nominal_capacity =
      read_u16(data_8c_, field_start + 10) / 10.0f;

  const uint16_t battery_level =
      read_u16(data_8c_, field_start + 12);

  const uint16_t battery_health_raw =
      read_u16(data_8c_, field_start + 14);

  // Fehlercode und MOSFET-Status aus 0x8D
  const uint16_t problem_pos = 8 + idx + 6;
  const uint16_t mosfet_pos = 8 + idx + 8;

  if (problem_pos + 2 > data_8d_len_ ||
      mosfet_pos >= data_8d_len_) {
    ESP_LOGE(
        TAG,
        "[%s] Zusatzdaten aus 0x8D unvollständig",
        device_name_.c_str()
    );
    return;
  }

  const uint16_t status_start = 8 + idx + 2;
  const uint16_t extra_warn = read_u16(data_8d_, status_start);
  const uint16_t warn_bytes = static_cast<uint16_t>(data_8d_[status_start + 2]) << 8;
  const uint16_t prot_bytes = read_u16(data_8d_, problem_pos);

  uint32_t problem_code = (static_cast<uint32_t>(warn_bytes) << 16) | prot_bytes;
  if (problem_code == 0 && extra_warn != 0) problem_code = extra_warn;

  std::string problem_text;
  auto add_f = [&](bool c, const char *t) {
    if (!c) return;
    if (!problem_text.empty()) problem_text += ", ";
    problem_text += t;
  };
  if (extra_warn == 0 && warn_bytes == 0 && prot_bytes == 0) {
    problem_text = "Normalbetrieb";
  } else {
    add_f(warn_bytes & 0x0001, "Zell-Überspannung (Warnung)");
    add_f(warn_bytes & 0x0002, "Zell-Unterspannung (Warnung)");
    add_f(warn_bytes & 0x0004, "Pack-Überspannung (Warnung)");
    add_f(warn_bytes & 0x0008, "Pack-Unterspannung (Warnung)");
    add_f(warn_bytes & 0x0010, "Lade-Übertemperatur (Warnung)");
    add_f(warn_bytes & 0x0020, "Lade-Untertemperatur (Warnung)");
    add_f(warn_bytes & 0x0040, "Entlade-Übertemperatur (Warnung)");
    add_f(warn_bytes & 0x0080, "Entlade-Untertemperatur (Warnung)");
    add_f(warn_bytes & 0x0100, "Lade-Überstrom (Warnung)");
    add_f(warn_bytes & 0x0200, "Entlade-Überstrom (Warnung)");
    add_f(prot_bytes & 0x0001, "Zell-Überspannung (Warnung)");
    add_f(prot_bytes & 0x0002, "Zell-Unterspannung (Warnung)");
    add_f(prot_bytes & 0x0004, "Pack-Überspannung (Warnung)");
    add_f(prot_bytes & 0x0008, "Pack-Unterspannung (Warnung)");
    add_f(prot_bytes & 0x0010, "Lade-Übertemperatur (Warnung)");
    add_f(prot_bytes & 0x0020, "Lade-Untertemperatur (Warnung)");
    add_f(prot_bytes & 0x0040, "Entlade-Übertemperatur (Warnung)");
    add_f(prot_bytes & 0x0080, "Entlade-Untertemperatur (Warnung)");
    add_f(prot_bytes & 0x0100, "Zell-Überspannung (Schutz)");
    add_f(prot_bytes & 0x0200, "Zell-Unterspannung (Schutz)");
    add_f(prot_bytes & 0x0400, "Pack-Überspannung (Schutz)");
    add_f(prot_bytes & 0x0800, "Pack-Unterspannung (Schutz)");
    add_f(prot_bytes & 0x1000, "Überstrom (Schutz)");
    add_f(prot_bytes & 0x2000, "Kurzschluss (Schutz)");
    add_f(prot_bytes & 0x4000, "Temperatur-Schutz aktiv");
    add_f(prot_bytes & 0x8000, "BMS-Systemfehler");
    char hex_buf[32];
    snprintf(hex_buf, sizeof(hex_buf), " [0x%04X-%04X-%04X]", extra_warn, warn_bytes, prot_bytes);
    if (problem_text.empty()) problem_text = std::string("BMS-Hinweis") + hex_buf;
    else problem_text += hex_buf;
  }

  const uint8_t mosfets = data_8d_[mosfet_pos];

  const bool charge_mosfet = (mosfets & 0x02) != 0;
  const bool discharge_mosfet = (mosfets & 0x04) != 0;

  const float power = voltage * current;

  // Messwerte an Home Assistant veröffentlichen
  if (voltage_sensor_ != nullptr)
    voltage_sensor_->publish_state(voltage);

  if (current_sensor_ != nullptr)
    current_sensor_->publish_state(current);

  if (power_sensor_ != nullptr)
    power_sensor_->publish_state(power);

  if (battery_level_sensor_ != nullptr)
    battery_level_sensor_->publish_state(battery_level);

  if (cycles_sensor_ != nullptr)
    cycles_sensor_->publish_state(cycles);

  if (nominal_capacity_sensor_ != nullptr)
    nominal_capacity_sensor_->publish_state(nominal_capacity);

  if (cycle_charge_sensor_ != nullptr)
    cycle_charge_sensor_->publish_state(cycle_charge);

  if (battery_health_sensor_ != nullptr)
    battery_health_sensor_->publish_state(battery_health_raw);

  if (cell_delta_sensor_ != nullptr)
    cell_delta_sensor_->publish_state(delta_voltage * 1000.0f);

  if (problem_code_sensor_ != nullptr)
    problem_code_sensor_->publish_state(problem_code);

  if (problem_text_sensor_ != nullptr)
    problem_text_sensor_->publish_state(problem_text);

  if (cell_count > 0 && cell_voltage_1_sensor_ != nullptr)
    cell_voltage_1_sensor_->publish_state(cell_voltages[0]);

  if (cell_count > 1 && cell_voltage_2_sensor_ != nullptr)
    cell_voltage_2_sensor_->publish_state(cell_voltages[1]);

  if (cell_count > 2 && cell_voltage_3_sensor_ != nullptr)
    cell_voltage_3_sensor_->publish_state(cell_voltages[2]);

  if (cell_count > 3 && cell_voltage_4_sensor_ != nullptr)
    cell_voltage_4_sensor_->publish_state(cell_voltages[3]);

  if (temp_count > 0 && temperature_1_sensor_ != nullptr)
    temperature_1_sensor_->publish_state(temperatures[0]);

  if (temp_count > 1 && temperature_2_sensor_ != nullptr)
    temperature_2_sensor_->publish_state(temperatures[1]);

  if (temp_count > 2 && temperature_3_sensor_ != nullptr)
    temperature_3_sensor_->publish_state(temperatures[2]);

  if (temp_count > 3 && temperature_4_sensor_ != nullptr)
    temperature_4_sensor_->publish_state(temperatures[3]);

  if (charge_mosfet_binary_sensor_ != nullptr)
    charge_mosfet_binary_sensor_->publish_state(charge_mosfet);

  if (discharge_mosfet_binary_sensor_ != nullptr)
    discharge_mosfet_binary_sensor_->publish_state(discharge_mosfet);

  // Ausgabe
  ESP_LOGI(
      TAG,
      "========== WATTCYCLE %s ==========",
      device_name_.c_str()
  );

  ESP_LOGI(TAG, "Spannung: %.2f V", voltage);
  ESP_LOGI(TAG, "Strom: %.2f A", current);
  ESP_LOGI(TAG, "Leistung: %.2f W", power);

  ESP_LOGI(TAG, "Ladezustand: %u %%", battery_level);
  ESP_LOGI(TAG, "Zyklen: %u", cycles);
  ESP_LOGI(TAG, "Nominale Kapazität: %.1f Ah", nominal_capacity);
  ESP_LOGI(TAG, "Zyklusladung: %.1f Ah", cycle_charge);

  ESP_LOGI(TAG, "Zellanzahl: %u", cell_count);

  for (uint8_t i = 0; i < cell_count; i++) {
    ESP_LOGI(
        TAG,
        "Zelle %u: %.3f V",
        i + 1,
        cell_voltages[i]
    );
  }

  ESP_LOGI(TAG, "Zelldifferenz: %.3f V", delta_voltage);

  ESP_LOGI(TAG, "Temperatursensoren: %u", temp_count);

  for (uint8_t i = 0; i < temp_count; i++) {
    ESP_LOGI(
        TAG,
        "Temperatur %u: %.1f °C",
        i + 1,
        temperatures[i]
    );
  }

  ESP_LOGI(TAG, "Problemcode: %lu (%s)", static_cast<unsigned long>(problem_code), problem_text.c_str());
  ESP_LOGI(TAG, "Lade-MOSFET: %s", charge_mosfet ? "AN" : "AUS");
  ESP_LOGI(TAG, "Entlade-MOSFET: %s", discharge_mosfet ? "AN" : "AUS");

  ESP_LOGD(
      TAG,
      "Batteriegesundheit Rohwert: 0x%04X",
      battery_health_raw
  );

  ESP_LOGI(TAG, "=========================================");
}

void WattcycleBLE::gattc_event_handler(
    esp_gattc_cb_event_t event,
    esp_gatt_if_t gattc_if,
    esp_ble_gattc_cb_param_t *param
) {
  switch (event) {
    case ESP_GATTC_SEARCH_CMPL_EVT: {
      ESP_LOGI(
          TAG,
          "[%s] Dienstsuche abgeschlossen",
          device_name_.c_str()
      );

      auto *unlock = parent()->get_characteristic(0xFFF0, 0xFFFA);
      auto *notify = parent()->get_characteristic(0xFFF0, 0xFFF1);
      auto *command = parent()->get_characteristic(0xFFF0, 0xFFF2);

      if (unlock == nullptr || notify == nullptr || command == nullptr) {
        ESP_LOGE(
            TAG,
            "[%s] Eine benötigte BMS-Charakteristik fehlt",
            device_name_.c_str()
        );
        set_phase_(Phase::IDLE);
        parent()->disconnect();
        return;
      }

      unlock_handle_ = unlock->handle;
      notify_handle_ = notify->handle;
      command_handle_ = command->handle;

      ESP_LOGI(
          TAG,
          "[%s] Handles: FFFA=0x%04X FFF1=0x%04X FFF2=0x%04X",
          device_name_.c_str(),
          unlock_handle_,
          notify_handle_,
          command_handle_
      );

      static const uint8_t hilink[] = {
          0x48, 0x69, 0x4C, 0x69, 0x6E, 0x6B
      };

      set_phase_(Phase::WAIT_HILINK_WRITE);
      write_(unlock_handle_, hilink, sizeof(hilink), "HiLink");
      break;
    }

    case ESP_GATTC_WRITE_CHAR_EVT: {
      if (param->write.status != ESP_GATT_OK) {
        ESP_LOGE(
            TAG,
            "[%s] BLE-Schreibfehler: Status %d",
            device_name_.c_str(),
            param->write.status
        );
        return;
      }

      if (param->write.handle == unlock_handle_ &&
          phase_ == Phase::WAIT_HILINK_WRITE) {

        ESP_LOGI(
            TAG,
            "[%s] HiLink geschrieben – lese FFFA",
            device_name_.c_str()
        );

        set_phase_(Phase::WAIT_UNLOCK_READ);

        esp_err_t err = esp_ble_gattc_read_char(
            parent()->get_gattc_if(),
            parent()->get_conn_id(),
            unlock_handle_,
            ESP_GATT_AUTH_REQ_NONE
        );

        if (err != ESP_OK) {
          ESP_LOGE(
              TAG,
              "[%s] FFFA-Leseaufruf fehlgeschlagen: %d",
              device_name_.c_str(),
              err
          );
        }
      }

      if (param->write.handle == command_handle_) {
        if (phase_ == Phase::WAIT_92_WRITE) {
          ESP_LOGI(
              TAG,
              "[%s] Befehl 0x92 geschrieben",
              device_name_.c_str()
          );
          set_phase_(Phase::WAIT_92_REPLY);
        }
        else if (phase_ == Phase::WAIT_8C_WRITE) {
          ESP_LOGI(
              TAG,
              "[%s] Befehl 0x8C geschrieben",
              device_name_.c_str()
          );
          set_phase_(Phase::WAIT_8C_REPLY);
        }
        else if (phase_ == Phase::WAIT_8D_WRITE) {
          ESP_LOGI(
              TAG,
              "[%s] Befehl 0x8D geschrieben",
              device_name_.c_str()
          );
          set_phase_(Phase::WAIT_8D_REPLY);
        }
      }
      break;
    }

    case ESP_GATTC_READ_CHAR_EVT: {
      if (param->read.handle != unlock_handle_ ||
          phase_ != Phase::WAIT_UNLOCK_READ) {
        break;
      }

      if (param->read.status != ESP_GATT_OK ||
          param->read.value_len == 0) {
        ESP_LOGE(
            TAG,
            "[%s] FFFA-Lesen fehlgeschlagen",
            device_name_.c_str()
        );
        return;
      }

      ESP_LOGI(
          TAG,
          "[%s] FFFA gelesen: %u Byte, erster Wert: 0x%02X",
          device_name_.c_str(),
          param->read.value_len,
          param->read.value[0]
      );

      if (param->read.value[0] != 1) {
        ESP_LOGE(
            TAG,
            "[%s] BMS-Freigabe nicht bestätigt",
            device_name_.c_str()
        );
        return;
      }

      ESP_LOGI(
          TAG,
          "[%s] BMS-Freigabe bestätigt – aktiviere Notifications",
          device_name_.c_str()
      );

      set_phase_(Phase::WAIT_NOTIFY_REG);

      esp_err_t err = parent()->register_for_notify(notify_handle_);

      if (err != ESP_OK) {
        ESP_LOGE(
            TAG,
            "[%s] Notification-Registrierung fehlgeschlagen: %d",
            device_name_.c_str(),
            err
        );
      }
      break;
    }

    case ESP_GATTC_REG_FOR_NOTIFY_EVT: {
      if (param->reg_for_notify.handle != notify_handle_ ||
          phase_ != Phase::WAIT_NOTIFY_REG) {
        break;
      }

      if (param->reg_for_notify.status != ESP_GATT_OK) {
        ESP_LOGE(
            TAG,
            "[%s] Notification-Registrierung abgelehnt: %d",
            device_name_.c_str(),
            param->reg_for_notify.status
        );
        return;
      }

      ESP_LOGI(
          TAG,
          "[%s] FFF1 Notification registriert – warte auf CCCD",
          device_name_.c_str()
      );
      set_phase_(Phase::WAIT_CCCD_WRITE);
      break;
    }

    case ESP_GATTC_WRITE_DESCR_EVT: {
      if (phase_ != Phase::WAIT_CCCD_WRITE) {
        break;
      }

      if (param->write.status != ESP_GATT_OK) {
        ESP_LOGE(
            TAG,
            "[%s] CCCD-Schreiben fehlgeschlagen: %d",
            device_name_.c_str(),
            param->write.status
        );
        return;
      }

      ESP_LOGI(
          TAG,
          "[%s] FFF1 Notifications aktiviert",
          device_name_.c_str()
      );
      send_92_();
      break;
    }

    case ESP_GATTC_NOTIFY_EVT: {
      if (param->notify.handle != notify_handle_) {
        break;
      }

      std::string hex;
      char byte[4];

      for (uint16_t i = 0; i < param->notify.value_len; i++) {
        snprintf(byte, sizeof(byte), "%02X ", param->notify.value[i]);
        hex += byte;
      }

      ESP_LOGI(
          TAG,
          "[%s] BMS-Antwort (%u Bytes): %s",
          device_name_.c_str(),
          param->notify.value_len,
          hex.c_str()
      );

      if (param->notify.value_len < 8) {
        break;
      }

      const uint8_t command = param->notify.value[5];

      // Check the complete frame before accepting or decoding any response.
      // The current WattCycle 314 Ah captures contain complete frames in one
      // notification; reject incomplete/fragmented data instead of parsing it.
      const bool expected_reply =
          (command == 0x92 && phase_ == Phase::WAIT_92_REPLY) ||
          (command == 0x8C && phase_ == Phase::WAIT_8C_REPLY) ||
          (command == 0x8D && phase_ == Phase::WAIT_8D_REPLY);
      if (expected_reply) {
        const char *validation_error = validate_response_frame(
            param->notify.value, param->notify.value_len, command
        );
        if (validation_error != nullptr) {
          ESP_LOGW(
              TAG,
              "[%s] Antwort 0x%02X verworfen: %s (Länge %u)",
              device_name_.c_str(),
              command,
              validation_error,
              param->notify.value_len
          );
          // Leave the state machine recoverable. A failed 0x92 is followed by
          // the first normal poll; failed measurement frames are retried by
          // the already scheduled next poll interval.
          set_phase_(Phase::DONE);
          if (command == 0x92) schedule_poll_(initial_delay_ms_);
          break;
        }
      }

      if (command == 0x92 && phase_ == Phase::WAIT_92_REPLY) {
        ESP_LOGI(
            TAG,
            "[%s] Geräteinformationen empfangen",
            device_name_.c_str()
        );

        set_phase_(Phase::DONE);

        ESP_LOGI(
            TAG,
            "[%s] Erste Messabfrage in %lu ms",
            device_name_.c_str(),
            static_cast<unsigned long>(initial_delay_ms_)
        );

        schedule_poll_(initial_delay_ms_);
      }
      else if (command == 0x8C && phase_ == Phase::WAIT_8C_REPLY) {
        ESP_LOGI(
            TAG,
            "[%s] Messdatenantwort 0x8C empfangen",
            device_name_.c_str()
        );

        if (param->notify.value_len > sizeof(data_8c_)) {
          ESP_LOGE(
              TAG,
              "[%s] 0x8C-Antwort zu groß",
              device_name_.c_str()
          );
          return;
        }

        memcpy(data_8c_, param->notify.value, param->notify.value_len);
        data_8c_len_ = param->notify.value_len;

        send_8d_();
      }
      else if (command == 0x8D && phase_ == Phase::WAIT_8D_REPLY) {
        ESP_LOGI(
            TAG,
            "[%s] Zusatzdatenantwort 0x8D empfangen",
            device_name_.c_str()
        );

        if (param->notify.value_len > sizeof(data_8d_)) {
          ESP_LOGE(
              TAG,
              "[%s] 0x8D-Antwort zu groß",
              device_name_.c_str()
          );
          return;
        }

        memcpy(data_8d_, param->notify.value, param->notify.value_len);
        data_8d_len_ = param->notify.value_len;

        decode_();

        ESP_LOGI(
            TAG,
            "[%s] Messdatenabfrage vollständig abgeschlossen",
            device_name_.c_str()
        );

        set_phase_(Phase::DONE);
      }

      break;
    }

    case ESP_GATTC_DISCONNECT_EVT: {
      ESP_LOGW(
          TAG,
          "[%s] BLE-Verbindung getrennt – Protokollzustand wird zurückgesetzt",
          device_name_.c_str()
      );

      set_phase_(Phase::IDLE);
      unlock_handle_ = 0;
      notify_handle_ = 0;
      command_handle_ = 0;
      data_8c_len_ = 0;
      data_8d_len_ = 0;
      break;
    }

    default:
      break;
  }
}

}  // namespace wattcycle_ble
}  // namespace esphome

