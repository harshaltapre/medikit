from build123d import *

# ==============================================================================
# Smart Medicine Dispenser - 3D Pin Connection Wiring CAD (Lower Box Layout)
# ==============================================================================

T = 3.0
W = 180.0

C_BASE   = Color(0.88, 0.90, 0.93)
C_PCB    = Color(0.10, 0.45, 0.22)
C_MOD    = Color(0.12, 0.24, 0.58)
C_BAT    = Color(0.82, 0.25, 0.18)
C_SERVO  = Color(0.12, 0.45, 0.82)
C_RED    = Color(0.90, 0.15, 0.15)  # +5V / VBAT+
C_BLK    = Color(0.12, 0.12, 0.14)  # GND
C_ORG    = Color(0.95, 0.55, 0.10)  # Servo PWM D5 (Rotor)
C_YEL    = Color(0.95, 0.82, 0.10)  # Servo PWM D6 (Shutter)
C_BLU    = Color(0.15, 0.60, 0.95)  # I2C SDA (D2)
C_GRN    = Color(0.15, 0.80, 0.35)  # I2C SCL (D1)
C_PIN    = Color(0.85, 0.70, 0.20)  # Gold header pins

def make_wire(pts, color, label, radius=0.65):
    """Sweep a circular wire along orthogonal 3D waypoints."""
    with BuildPart() as bp:
        with BuildLine() as ln:
            for i in range(len(pts) - 1):
                Line(pts[i], pts[i + 1])
        with BuildSketch(Plane(origin=pts[0], z_dir=(pts[1][0]-pts[0][0], pts[1][1]-pts[0][1], pts[1][2]-pts[0][2]))):
            Circle(radius=radius)
        sweep()
    p = bp.part
    p.label = label
    p.color = color
    return p

# Base reference plate (180 x 180 x 3 mm)
with BuildPart() as p_base:
    with Locations((0, 0, T / 2)):
        Box(W, W, T)
base = p_base.part
base.label = "Wiring_Base_Plate_180x180"
base.color = C_BASE

# Modules (matching exact lower box coordinates)
with BuildPart() as p_zeropcb:
    with Locations((46.0, 46.0, T + 0.8)):
        Box(70.0, 50.0, 1.6)
    with Locations((46.0, 46.0, T + 1.6 + 2.5)):
        Box(58.0, 31.0, 5.0)
nodemcu = p_zeropcb.part
nodemcu.label = "NodeMCU_ESP8266_on_ZeroPCB"
nodemcu.color = C_PCB

with BuildPart() as p_rtc:
    with Locations((-24.0, 56.0, T + 2.5)):
        Box(38.0, 22.0, 5.0)
rtc = p_rtc.part
rtc.label = "DS3231_RTC"
rtc.color = C_MOD

with BuildPart() as p_bat:
    with Locations((-66.0, -2.0, T + 9.5)):
        with Locations(Location((0, 0, 0), (90, 0, 0))):
            Cylinder(radius=9.5, height=66.0)
    with Locations((-66.0, -2.0, T + 1.0)):
        Box(21.0, 70.0, 2.0)
bat = p_bat.part
bat.label = "Battery_18650_3V7"
bat.color = C_BAT

with BuildPart() as p_tp:
    with Locations((-66.0, 62.0, T + 2.0)):
        Box(18.0, 28.0, 4.0)
tp4056 = p_tp.part
tp4056.label = "TP4056_Charger"
tp4056.color = C_MOD

with BuildPart() as p_boost:
    with Locations((60.0, -24.0, T + 3.0)):
        Box(18.0, 36.0, 6.0)
boost = p_boost.part
boost.label = "MT3608_Boost_5V"
boost.color = C_MOD

with BuildPart() as p_s1:
    with Locations((-5.5, 0.0, T + 12.0)):
        Box(23.0, 12.2, 18.0)
servo_rotor = p_s1.part
servo_rotor.label = "Servo2_Center_Rotor"
servo_rotor.color = C_SERVO

with BuildPart() as p_s2:
    with Locations((40.0, -52.0, T + 10.0)):
        Box(12.2, 23.0, 18.0)
servo_shutter = p_s2.part
servo_shutter.label = "Servo1_Drop_Shutter"
servo_shutter.color = C_SERVO

# 3D Routed Wires (clean orthogonal paths above Z = 10..20 mm)
wires = [
    # Battery+ -> TP4056 B+
    make_wire([(-66, 31, 12), (-66, 48, 12), (-66, 48, 7)], C_RED, "Wire_BatPlus_to_TP4056_BPlus"),
    # Battery- -> TP4056 B-
    make_wire([(-66, -35, 12), (-80, -35, 12), (-80, 48, 12), (-70, 48, 7)], C_BLK, "Wire_BatMinus_to_TP4056_BMinus"),
    # TP4056 OUT+ -> MT3608 IN+
    make_wire([(-60, 48, 7), (-60, 38, 14), (56, 38, 14), (56, -6, 14), (56, -6, 9)], C_RED, "Wire_TP4056_OUTPlus_to_MT3608_INPlus"),
    # TP4056 OUT- -> MT3608 IN-
    make_wire([(-72, 48, 7), (-72, 42, 16), (64, 42, 16), (64, -6, 16), (64, -6, 9)], C_BLK, "Wire_TP4056_OUTMinus_to_MT3608_INMinus"),
    # MT3608 OUT+ (5V) -> NodeMCU VIN
    make_wire([(56, -42, 9), (56, -46, 18), (78, -46, 18), (78, 28, 18), (66, 28, 10)], C_RED, "Wire_MT3608_5V_to_NodeMCU_VIN"),
    # MT3608 OUT- (GND) -> NodeMCU GND
    make_wire([(64, -42, 9), (64, -48, 20), (82, -48, 20), (82, 24, 20), (62, 24, 10)], C_BLK, "Wire_MT3608_GND_to_NodeMCU_GND"),
    # MT3608 5V -> Servo1 (Shutter) & Servo2 (Rotor) VCC
    make_wire([(56, -42, 9), (44, -42, 14), (44, -52, 14)], C_RED, "Wire_5V_to_Servo1_Shutter_VCC"),
    make_wire([(56, -42, 9), (56, -15, 18), (6, -15, 18), (6, 0, 18)], C_RED, "Wire_5V_to_Servo2_Rotor_VCC"),
    # GND -> Servo1 & Servo2 GND
    make_wire([(64, -42, 9), (48, -42, 12), (48, -56, 12)], C_BLK, "Wire_GND_to_Servo1_Shutter_GND"),
    make_wire([(64, -42, 9), (64, -18, 20), (2, -18, 20), (2, -4, 20)], C_BLK, "Wire_GND_to_Servo2_Rotor_GND"),
    # NodeMCU D5 (GPIO14) -> Servo2 (Center Rotor) PWM
    make_wire([(26, 36, 10), (26, 12, 16), (-2, 12, 16), (-2, 6, 16)], C_ORG, "Wire_NodeMCU_D5_to_Servo2_Rotor_PWM"),
    # NodeMCU D6 (GPIO12) -> Servo1 (Drop Shutter) PWM
    make_wire([(30, 36, 10), (30, -30, 16), (36, -30, 16), (36, -44, 16)], C_YEL, "Wire_NodeMCU_D6_to_Servo1_Shutter_PWM"),
    # NodeMCU 3V3 -> DS3231 VCC
    make_wire([(22, 60, 10), (-6, 60, 14)], C_RED, "Wire_NodeMCU_3V3_to_RTC_VCC"),
    # NodeMCU GND -> DS3231 GND
    make_wire([(22, 56, 10), (-6, 56, 12)], C_BLK, "Wire_NodeMCU_GND_to_RTC_GND"),
    # NodeMCU D2 (SDA) -> DS3231 SDA
    make_wire([(22, 52, 10), (-6, 52, 14)], C_BLU, "Wire_NodeMCU_D2_to_RTC_SDA"),
    # NodeMCU D1 (SCL) -> DS3231 SCL
    make_wire([(22, 48, 10), (-6, 48, 16)], C_GRN, "Wire_NodeMCU_D1_to_RTC_SCL"),
]

result = Compound(children=[base, nodemcu, rtc, bat, tp4056, boost, servo_rotor, servo_shutter] + wires)
