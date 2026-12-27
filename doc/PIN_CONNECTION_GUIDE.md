# MediKit Hardware Pin Connection Guide

Wiring reference matching [`SmartMedicineDispenser/SmartMedicineDispenser.ino`](../SmartMedicineDispenser/SmartMedicineDispenser.ino) for the finalized **NodeMCU ESP8266 + Position-Aware Dual-Servo (`360°` + `180°`) + `DS3231` RTC + Rechargeable `3.7 V` Li-Ion & `TP4056` + `MT3608` `5 V` Boost** hardware (headless unit—real-time data displayed on the **MediKit Android App**).

![Pin Connection & Wiring Diagram](./images/fig3_hardware_wiring.jpg)

---

## 1. Signal Pinout (NodeMCU ESP8266 `ESP-12E`)

| Module | Module Pin / Wire | NodeMCU Pin | ESP8266 GPIO | Function |
| :--- | :--- | :---: | :---: | :--- |
| **Servo 1 (`360°` Wheel Rotor)** | **Signal** *(Orange / Yellow)* | **`D5`** | `GPIO 14` | Rotates 8-slot compartment wheel (`45°`/slot) |
| **Servo 2 (`180°` Slot Gate)** | **Signal** *(Orange / Yellow)* | **`D7`** | `GPIO 13` | Closes (`90°`) & opens (`0°`) drop slit gate |
| **`DS3231` RTC Module** | **`SDA`** | **`D2`** | `GPIO 4` | I²C Data (`0x68`) |
| **`DS3231` RTC Module** | **`SCL`** | **`D1`** | `GPIO 5` | I²C Clock (`0x68`) |
| **`DS3231` RTC Module** | **`VCC`** | **`3V3`** | `3.3 V` | Keeps I²C pull-ups `3.3 V`-safe |
| **`DS3231` RTC Module** | **`GND`** | **`GND`** | `GND` | Common ground |
| **Reserved IR Input** | *Not installed* | `D6` | `GPIO 12` | Disabled (`ENABLE_IR_SLOT_SENSOR 0`) |

*(Leave `SQW` and `32K` on `DS3231` unconnected.)*

---

## 2. Power & Charging Connections (`18650` Li-Ion + `TP4056` + `MT3608` `5 V` Boost)

| From | Pin | To | Pin / Wire | Notes |
| :--- | :---: | :--- | :---: | :--- |
| **`3.7 V` `18650` Li-Ion Cell** | **`+` / `-`** | **`TP4056` Module** | **`B+` / `B-`** | Verify polarity carefully |
| **`TP4056` Module** | **`OUT+`** | **ON/OFF Switch → `MT3608` Boost** | **`IN+`** | Switch isolates battery during USB flashing |
| **`TP4056` Module** | **`OUT-`** | **`MT3608` Boost Converter** | **`IN-`** | Protected battery ground |
| **`MT3608` Boost (`OUT+`)** | **`+5V`** | **NodeMCU `VIN` + Servo 1 & 2 Red (`VCC`)** | **`+5V` Rail** | Tune boost output to **`5.0 V`** before connecting |
| **`MT3608` Boost (`OUT-`)** | **`GND`** | **NodeMCU + Both Servos + `DS3231`** | **Common `GND`** | All grounds must be tied together |

---

## 3. Pre-Power Safety Checklist

1. **Tune `MT3608` Boost to `5.0 V` first** using a multimeter before connecting the NodeMCU and servos.
2. **Never power servos from NodeMCU `3V3`**—always wire Servo 1 & 2 Red (`VCC`) directly to the `+5V` rail (add an optional `470 µF` capacitor across `+5V` and `GND` to prevent voltage dips during rotation).
3. **Common Ground (`GND`) is mandatory** across the boost converter, NodeMCU, `DS3231`, and both servos.
4. **Flip the battery ON/OFF switch OFF** before plugging the NodeMCU into your PC USB port to flash firmware.
