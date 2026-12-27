# Smart Medicine Dispenser — Pin Connections & Wiring Guide

## Hardware Components
1. **Controller:** NodeMCU ESP8266 (`ESP-12E`, mounted on Zero PCB)
2. **Real-Time Clock:** DS3231 RTC Module (I²C, `0x68`)
3. **Actuators:**
   - **Servo 1 (8-Slot Carousel Rotor):** SG90 `360°` Continuous-Rotation Servo (rotates 8-compartment wheel, `45°` per slot)
   - **Servo 2 (Drop Slit Gate):** SG90 `180°` Positional Servo (closes at `90°`, opens at `0°` over drop slit)
4. **Power System:**
   - **Battery:** `3.7 V` Li-ion (`18650`)
   - **Charger:** `TP4056` Li-ion Charging & Protection Module
   - **Voltage Regulator:** `MT3608` DC-DC Boost Converter (adjusted to **`5.0 V`** output)

---

## Complete Pin-to-Pin Wiring Table

### 1. Power & Charging Stage
| Source Module | Source Pin | Destination Module | Destination Pin | Wire Color | Notes |
|---|---|---|---|---|---|
| `3.7 V` Li-ion Battery | `+` (Positive) | `TP4056` Charger | `B+` | Red | Battery positive |
| `3.7 V` Li-ion Battery | `-` (Negative) | `TP4056` Charger | `B-` | Black | Battery negative |
| `TP4056` Charger | `OUT+` | `MT3608` Boost (via switch) | `IN+` | Red | Protected battery output |
| `TP4056` Charger | `OUT-` | `MT3608` Boost | `IN-` | Black | Common ground |
| `MT3608` Boost (`5.0 V`) | `OUT+` | NodeMCU ESP8266 | `VIN` | Red | Regulated `5.0 V` rail |
| `MT3608` Boost (`5.0 V`) | `OUT-` | NodeMCU ESP8266 | `GND` | Black | Common ground |
| `MT3608` Boost (`5.0 V`) | `OUT+` | Servo 1 & Servo 2 | `VCC` (Red) | Red | Direct `5 V` servo power (never draw servo current from NodeMCU `3V3`) |
| `MT3608` Boost (`5.0 V`) | `OUT-` | Servo 1 & Servo 2 | `GND` (Brown/Black) | Black | Common ground |

> [!IMPORTANT]
> Adjust the `MT3608` potentiometer to **`5.0 V`** with a multimeter **before** connecting the NodeMCU and servos.

### 2. DS3231 RTC Module $\leftrightarrow$ NodeMCU ESP8266 (I²C)
| DS3231 Pin | NodeMCU Pin | ESP8266 GPIO | Wire Color | Notes |
|---|---|---|---|---|
| `VCC` | `3V3` | `3.3 V` | Red | `3.3 V` logic-safe supply |
| `GND` | `GND` | Ground | Black | Common ground |
| `SDA` | `D2` | `GPIO 4` | Blue | I²C Data |
| `SCL` | `D1` | `GPIO 5` | Green | I²C Clock |

### 3. Servo Motors $\leftrightarrow$ NodeMCU ESP8266 (PWM)
| Servo | Function | Signal Pin (Orange/Yellow) | NodeMCU Pin | ESP8266 GPIO | Power (`VCC` / `GND`) |
|---|---|---|---|---|---|
| **Servo 1 (`360°` Wheel)** | Rotates 8-compartment wheel (`45°`/slot) | `SIG` (Orange) | `D5` | `GPIO 14` | `5 V` (`MT3608 OUT+`) / `GND` |
| **Servo 2 (`180°` Gate)** | Opens (`0°`) / closes (`90°`) drop slit gate | `SIG` (Yellow) | `D7` | `GPIO 13` | `5 V` (`MT3608 OUT+`) / `GND` |

*(Note: `D6` / `GPIO 12` is reserved in firmware for an optional future IR slot marker sensor with `ENABLE_IR_SLOT_SENSOR 0` disabled by default; no physical IR sensor is installed.)*

---

## Generated CAD & Wiring Files
- **3D Mechanical Assembly:** [smart_medicine_dispenser.step](file:///d:/Student%20Projects/Smart%20medicine%20Dispenser/cad/smart_medicine_dispenser.step), [smart_medicine_dispenser.stl](file:///d:/Student%20Projects/Smart%20medicine%20Dispenser/cad/smart_medicine_dispenser.stl)
- **CAD Scripts:** [build_dispenser_cad.py](file:///d:/Student%20Projects/Smart%20medicine%20Dispenser/cad/build_dispenser_cad.py), [build_wiring_cad.py](file:///d:/Student%20Projects/Smart%20medicine%20Dispenser/cad/build_wiring_cad.py)
