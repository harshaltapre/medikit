from build123d import *
import math

T = 3.0            # 3 mm PVC foam board thickness
W = 180.0          # 180 mm (18 cm) square footprint
H_BOX = 40.0       # 40 mm (4 cm) height per stacked box
INNER_W = W - 2 * T  # 174 mm

C_PVC_WHITE = Color(0.92, 0.93, 0.95)
C_PVC_LIGHT = Color(0.84, 0.86, 0.90)
C_PVC_LID   = Color(0.96, 0.96, 0.98)
C_SERVO     = Color(0.12, 0.45, 0.82)
C_PCB       = Color(0.10, 0.45, 0.22)
C_MODULE    = Color(0.10, 0.22, 0.55)
C_BATTERY   = Color(0.82, 0.25, 0.18)

def make_box_frame(z_base: float, height: float, front_cutout_w: float = 0.0, front_cutout_h: float = 0.0):
    with BuildPart() as bp:
        with Locations((0, 0, z_base + height / 2)):
            Box(W, W, height)
            Box(INNER_W, INNER_W, height + 2.0, mode=Mode.SUBTRACT)
        if front_cutout_w > 0 and front_cutout_h > 0:
            with Locations((0, -W / 2 + T / 2, z_base + front_cutout_h / 2)):
                Box(front_cutout_w, T + 4.0, front_cutout_h, mode=Mode.SUBTRACT)
        if z_base < 10.0:
            with Locations((46.0, W / 2 - T / 2, z_base + 10.0)):
                Box(14.0, T + 4.0, 9.0, mode=Mode.SUBTRACT)
            with Locations((-66.0, W / 2 - T / 2, z_base + 8.0)):
                Box(12.0, T + 4.0, 8.0, mode=Mode.SUBTRACT)
    return bp.part

def make_sg90(pos_xyz, rot_deg=(0, 0, 0), label="SG90"):
    with BuildPart() as bp:
        Box(23.0, 12.2, 22.5)
        with Locations((0, 0, 6.0)):
            Box(32.5, 12.2, 2.5)
        with Locations((5.5, 0, 11.25 + 2.5)):
            Cylinder(radius=5.8, height=5.0)
        with Locations((5.5, 0, 11.25 + 6.5)):
            Cylinder(radius=2.4, height=4.0)
    p = bp.part.rotate(Axis.X, rot_deg[0]).rotate(Axis.Y, rot_deg[1]).rotate(Axis.Z, rot_deg[2])
    p = p.translate(pos_xyz)
    p.label = label
    p.color = C_SERVO
    return p

# 1. LOWER BOX BASE PLATE (Z = 0 .. 3 mm)
with BuildPart() as p_base:
    with Locations((0, 0, T / 2)):
        Box(W, W, T)
base_plate = p_base.part
base_plate.label = "Lower_Base_Plate"
base_plate.color = C_PVC_LIGHT

# 2. LOWER BOX WALLS (Z = 3 .. 40 mm)
lower_walls = make_box_frame(T, H_BOX - T, front_cutout_w=58.0, front_cutout_h=28.0)
lower_walls.label = "Lower_Box_Walls"
lower_walls.color = C_PVC_WHITE

# 3. FRONT PILL CHUTE & PICKUP TRAY
with BuildPart() as p_chute:
    with Locations((0, -65.0, 16.0)):
        with Locations(Location((0, 0, 0), (26, 0, 0))):
            Box(48.0, 50.0, T)
    with Locations((0, -111.0, 1.5)):
        Box(54.0, 42.0, T)
    with Locations((0, -130.5, 9.0)):
        Box(54.0, T, 12.0)
    for sx in (-25.5, 25.5):
        with Locations((sx, -109.5, 9.0)):
            Box(T, 39.0, 12.0)
        with Locations((sx, -64.5, 16.0)):
            Box(T, 45.0, 26.0)
chute = p_chute.part
chute.label = "Pill_Chute_And_Tray"
chute.color = C_PVC_LIGHT

# 4. CENTER SERVO MOUNTING PEDESTAL & SERVO #2 (ROTOR DRIVE)
with BuildPart() as p_pedestal:
    with Locations((-5.5, 0, T + 6.0)):
        Box(36.0, 24.0, 12.0)
pedestal = p_pedestal.part
pedestal.label = "Center_Servo_Pedestal"
pedestal.color = C_PVC_LIGHT

rotor_servo = make_sg90((-5.5, 0.0, 26.25), label="Servo_Rotor_Center")

with BuildPart() as p_horn:
    with Locations((0, 0, 44.25)):
        Cylinder(radius=8.0, height=1.5)
    with Locations((0, 0, 44.25)):
        Cylinder(radius=2.4, height=2.0, mode=Mode.SUBTRACT)
rotor_horn = p_horn.part
rotor_horn.label = "Rotor_Servo_Horn_Coupler"
rotor_horn.color = C_PVC_LID

# 5. UNDER-DECK SHUTTER SERVO #1 & PVC SHUTTER PADDLE
with BuildPart() as p_shutter_mount:
    with Locations((40.0, -52.0, T + 1.0)):
        Box(16.0, 34.0, 2.0)
shutter_mount = p_shutter_mount.part
shutter_mount.label = "Shutter_Servo_Stand"
shutter_mount.color = C_PVC_LIGHT

shutter_servo = make_sg90((40.0, -52.0, 16.25), rot_deg=(0, 0, 90), label="Servo_Drop_Shutter")

with BuildPart() as p_paddle:
    with Locations((21.0, -52.0, 37.5)):
        Box(44.0, 26.0, T)
shutter_paddle = p_paddle.part
shutter_paddle.label = "Shutter_Paddle"
shutter_paddle.color = C_PVC_WHITE

# 6. ELECTRONICS IN LOWER BOX
with BuildPart() as p_zeropcb:
    with Locations((46.0, 46.0, T + 0.8)):
        Box(70.0, 50.0, 1.6)
    with Locations((46.0, 46.0, T + 1.6 + 2.5)):
        Box(58.0, 31.0, 5.0)
zeropcb = p_zeropcb.part
zeropcb.label = "NodeMCU_ZeroPCB"
zeropcb.color = C_PCB

with BuildPart() as p_rtc:
    with Locations((-24.0, 56.0, T + 2.5)):
        Box(38.0, 22.0, 5.0)
rtc_mod = p_rtc.part
rtc_mod.label = "DS3231_RTC_Module"
rtc_mod.color = C_MODULE

with BuildPart() as p_bat:
    with Locations((-66.0, -2.0, T + 9.5)):
        with Locations(Location((0, 0, 0), (90, 0, 0))):
            Cylinder(radius=9.5, height=66.0)
    with Locations((-66.0, -2.0, T + 1.0)):
        Box(21.0, 70.0, 2.0)
battery = p_bat.part
battery.label = "LiIon_18650_Battery"
battery.color = C_BATTERY

with BuildPart() as p_tp4056:
    with Locations((-66.0, 62.0, T + 2.0)):
        Box(18.0, 28.0, 4.0)
tp4056 = p_tp4056.part
tp4056.label = "TP4056_Charger"
tp4056.color = C_MODULE

with BuildPart() as p_boost:
    with Locations((60.0, -24.0, T + 3.0)):
        Box(18.0, 36.0, 6.0)
boost_conv = p_boost.part
boost_conv.label = "MT3608_Boost_Converter"
boost_conv.color = C_MODULE

# 7. STATIONARY DECK PLATE (Z = 40 .. 43 mm)
with BuildPart() as p_deck:
    with Locations((0, 0, H_BOX + T / 2)):
        Box(W, W, T)
    with Locations((0, 0, H_BOX + T / 2)):
        Cylinder(radius=6.5, height=T + 2.0, mode=Mode.SUBTRACT)
    with Locations((0, -52.0, H_BOX + T / 2)):
        Box(30.0, 22.0, T + 2.0, mode=Mode.SUBTRACT)
deck_plate = p_deck.part
deck_plate.label = "Upper_Deck_Plate"
deck_plate.color = C_PVC_LIGHT

# 8. UPPER BOX WALLS (Z = 43 .. 80 mm)
upper_walls = make_box_frame(H_BOX + T, H_BOX - T)
upper_walls.label = "Upper_Box_Walls"
upper_walls.color = C_PVC_WHITE

# 9. 8-COMPARTMENT OCTAGONAL ROTOR WHEEL (Open bottom, Z = 45 .. 75 mm)
ROTOR_Z = H_BOX + T + 2.0
ROTOR_H = 30.0
ROTOR_R_OUT = 78.0
ROTOR_R_IN = 75.0
HUB_R = 12.0

with BuildPart() as p_rotor:
    with BuildSketch(Plane.XY.offset(ROTOR_Z)):
        RegularPolygon(radius=ROTOR_R_OUT, side_count=8)
        RegularPolygon(radius=ROTOR_R_IN, side_count=8, mode=Mode.SUBTRACT)
    extrude(amount=ROTOR_H)
    with Locations((0, 0, ROTOR_Z + ROTOR_H / 2)):
        Cylinder(radius=HUB_R, height=ROTOR_H)
        Cylinder(radius=2.6, height=ROTOR_H + 2.0, mode=Mode.SUBTRACT)
    # 8 radial divider fins (oriented toward octagon vertices at 22.5 + i*45? RegularPolygon has vertices at i*45!)
    # At i*45 deg, vertex is at radius ROTOR_R_IN = 75 mm; mid-edge is at 69.29 mm.
    # Extending fin_len to 76.5 - HUB_R = 64.5 mm fuses cleanly into the octagon vertices!
    fin_len = 76.5 - HUB_R
    fin_mid = (76.5 + HUB_R) / 2.0
    for i in range(8):
        ang = i * 45.0
        rad = math.radians(ang)
        cx = fin_mid * math.cos(rad)
        cy = fin_mid * math.sin(rad)
        with Locations(Location((cx, cy, ROTOR_Z + ROTOR_H / 2), (0, 0, ang))):
            Box(fin_len, T, ROTOR_H)
rotor_wheel = p_rotor.part
rotor_wheel.label = "Rotor_Wheel_8_Compartments_Octagon"
rotor_wheel.color = C_PVC_WHITE

# 10. TOP LID (Solid 3 mm PVC lid at Z = 80 .. 83 mm + inner alignment lip)
with BuildPart() as p_lid:
    with Locations((0, 0, 2 * H_BOX + T / 2)):
        Box(W, W, T)
    with Locations((0, 0, 2 * H_BOX - 1.5)):
        Box(INNER_W - 2.0, INNER_W - 2.0, 3.0)
        Box(INNER_W - 8.0, INNER_W - 8.0, 4.0, mode=Mode.SUBTRACT)
    with Locations((0, -W / 2 - 6.0, 2 * H_BOX + T / 2)):
        Box(36.0, 12.0, T)
top_lid = p_lid.part
top_lid.label = "Top_Lid_Solid_PVC"
top_lid.color = C_PVC_LID

result = Compound(children=[
    base_plate,
    lower_walls,
    chute,
    pedestal,
    rotor_servo,
    rotor_horn,
    shutter_mount,
    shutter_servo,
    shutter_paddle,
    zeropcb,
    rtc_mod,
    battery,
    tp4056,
    boost_conv,
    deck_plate,
    upper_walls,
    rotor_wheel,
    top_lid,
])
