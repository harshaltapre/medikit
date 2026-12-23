# Smart Medicine Dispenser — Pin Connections & Wiring Guide

## Hardware Components
1. **Controller:** NodeMCU ESP8266 (mounted on Zero PCB)
2. **Real-Time Clock:** DS3231 RTC Module (I2C)
3. **Actuators:**
   - **Servo 1 (Drop Slit Shutter):** SG90 Micro Servo (opens/closes 30 × 22 mm pill drop slit)
   - **Servo 2 (Center Carousel Rotor):** SG90 / MG90S Servo (rotates 8-compartment octagonal wheel)
4. **Power System:**
   - **Battery:** 3.7V Li-ion (18650)
   - **Charger:** TP4056 Li-ion Charging Module
   - **Voltage Regulator:** MT3608 DC-DC Boost Converter (adjusted to **5.0V** output)

---

## Complete Pin-to-Pin Wiring Table

### 1. Power & Charging Stage
| Source Module | Source Pin | Destination Module | Destination Pin | Wire Color | Notes |
|---|---|---|---|---|---|
| 3.7V Li-ion Battery | `+` (Positive) | TP4056 Charger | `B+` | Red | Battery positive |
| 3.7V Li-ion Battery | `-` (Negative) | TP4056 Charger | `B-` | Black | Battery negative |
| TP4056 Charger | `OUT+` | MT3608 Boost | `IN+` | Red | Protected battery output |
| TP4056 Charger | `OUT-` | MT3608 Boost | `IN-` | Black | Common ground |
| MT3608 Boost (5.0V) | `OUT+` | NodeMCU ESP8266 | `VIN` | Red | Regulated 5.0V rail |
| MT3608 Boost (5.0V) | `OUT-` | NodeMCU ESP8266 | `GND` | Black | Common ground |
| MT3608 Boost (5.0V) | `OUT+` | Servo 1 & Servo 2 | `VCC` (Red) | Red | Direct 5V servo power (do not draw servo current from NodeMCU 3V3) |
| MT3608 Boost (5.0V) | `OUT-` | Servo 1 & Servo 2 | `GND` (Brown/Black) | Black | Common ground |

> [!IMPORTANT]
> Adjust the MT3608 potentiometer to **5.0V** with a multimeter **before** connecting the NodeMCU and Servos.

### 2. DS3231 RTC Module $\leftrightarrow$ NodeMCU ESP8266 (I2C)
| DS3231 Pin | NodeMCU Pin | ESP8266 GPIO | Wire Color | Notes |
|---|---|---|---|---|
| `VCC` | `3V3` | 3.3V | Red | 3.3V logic-safe supply |
| `GND` | `GND` | Ground | Black | Common ground |
| `SDA` | `D2` | `GPIO4` | Blue | I2C Data |
| `SCL` | `D1` | `GPIO5` | Green | I2C Clock |

### 3. Servo Motors $\leftrightarrow$ NodeMCU ESP8266 (PWM)
| Servo | Function | Signal Pin (Orange/Yellow) | NodeMCU Pin | ESP8266 GPIO | Power (`VCC` / `GND`) |
|---|---|---|---|---|---|
| **Servo 2 (Center)** | Rotates 8-compartment wheel | `SIG` (Orange) | `D5` | `GPIO14` | 5V (`MT3608 OUT+`) / `GND` |
| **Servo 1 (Under-deck)** | Opens/closes drop slit shutter | `SIG` (Yellow) | `D6` | `GPIO12` | 5V (`MT3608 OUT+`) / `GND` |

---

## Generated CAD & Wiring Files
- **3D Mechanical Assembly:** [smart_medicine_dispenser.step](file:///d:/Student%20Projects/Smart%20medicine%20Dispenser/cad/smart_medicine_dispenser.step), [smart_medicine_dispenser.stl](file:///d:/Student%20Projects/Smart%20medicine%20Dispenser/cad/smart_medicine_dispenser.stl)
- **CAD Scripts:** [build_dispenser_cad.py](file:///d:/Student%20Projects/Smart%20medicine%20Dispenser/cad/build_dispenser_cad.py), [build_wiring_cad.py](file:///d:/Student%20Projects/Smart%20medicine%20Dispenser/cad/build_wiring_cad.py)
