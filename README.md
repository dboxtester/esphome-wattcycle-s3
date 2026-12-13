# ESPHome Wattcycle BMS (ESP32-S3)

ESPHome External Component (`wattcycle_ble`) zur lokalen Bluetooth-LE-Abfrage von **Wattcycle LiFePO4 Batterien (TDT BMS)** direkt über einen **ESP32-S3** – komplett unabhängig von Cloud-Apps oder instabilen Home-Assistant-BLE-Proxys.

## Funktionen
- Direkter `HiLink`-Handshake & Abfrage der Register `0x92`, `0x8C` und `0x8D`
- Unterstützt mehrere Batterien gleichzeitig an einem ESP32-S3
- Einzelzellspannungen (Zelle 1–4), Zelldifferenz (mV) und Temperatursensoren (1–4)
- Gesamtspannung, Strom (+/-), Leistung, Ladezustand (SOC %), Zyklen und Kapazität
- Klartext-Statussensor (`Normalbetrieb` bzw. Warn- und Schutzmeldungen des TDT-BMS)
- Lade- und Entlade-MOSFET-Status

## Einbindung als External Component in ESPHome

Füge diesen Block in deine ESPHome-YAML ein, um die Komponente direkt von GitHub zu laden:

```yaml
external_components:
  - source:
      type: git
      url: https://github.com
      ref: main
    components: [ wattcycle_ble ]

esp32_ble_tracker:
  scan_parameters:
    active: true

ble_client:
  - mac_address: XX:XX:XX:XX:XX:XX
    id: wattcycle_ble_client
    auto_connect: true

wattcycle_ble:
  - id: wattcycle_protocol
    ble_client_id: wattcycle_ble_client
    name: wattcycle_bms
    update_interval: 30s
    voltage:
      name: "Spannung"
    current:
      name: "Strom"
    power:
      name: "Leistung"
    battery_level:
      name: "Ladezustand"
    cycles:
      name: "Ladezyklen"
    nominal_capacity:
      name: "Nominale Kapazität"
    cycle_charge:
      name: "Zyklusladung"
    cell_delta:
      name: "Zelldifferenz"
    problem_code:
      name: "Problemcode"
    problem_text:
      name: "Status"
    cell_voltage_1:
      name: "Zellspannung 1"
    cell_voltage_2:
      name: "Zellspannung 2"
    cell_voltage_3:
      name: "Zellspannung 3"
    cell_voltage_4:
      name: "Zellspannung 4"
    temperature_1:
      name: "Temperatur 1"
    temperature_2:
      name: "Temperatur 2"
    temperature_3:
      name: "Temperatur 3"
    temperature_4:
      name: "Temperatur 4"
    charge_mosfet:
      name: "Lade-MOSFET"
    discharge_mosfet:
      name: "Entlade-MOSFET"
```

Eine vollständige Beispielkonfiguration für zwei Batterien inklusive Energie-Dashboard-Sensoren findest du in der Datei [`wattcycle-s3.yaml`](wattcycle-s3.yaml).

## Credits & Lizenz

Das Bluetooth-LE-Protokoll (`HiLink`-Handshake sowie die Befehle `0x92`, `0x8C` und `0x8D` für Wattcycle / TDT-BMS) basiert auf den Vorarbeiten von [patman15/aiobmsble](https://github.com).

Lizenziert unter der **Apache-2.0-Lizenz**.
# ESPHome Wattcycle BMS (ESP32-S3)

ESPHome External Component und Beispielkonfiguration für Wattcycle LiFePO4 Batterien (TDT BMS) auf einem ESP32-S3.

## Credits & Lizenz
Das Bluetooth-LE-Protokoll (`HiLink`-Handshake sowie die Befehle `0x92`, `0x8C` und `0x8D`) basiert auf den Vorarbeiten von [patman15/aiobmsble](https://github.com).
Lizenziert unter der **Apache-2.0-Lizenz**.
