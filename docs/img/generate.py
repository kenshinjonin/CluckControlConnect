#!/usr/bin/env python3
"""Génère les schémas de la doc, en français et en anglais : python3 docs/img/generate.py"""
from html import escape
from pathlib import Path

RED, BLACK, BLUE, GREEN, PURPLE, ORANGE, BROWN = "#d32f2f", "#333", "#1565c0", "#2e7d32", "#7b1fa2", "#ef6c00", "#795548"

DEFS = """<defs>
<linearGradient id="wood" x1="0" x2="1"><stop offset="0" stop-color="#b9814a"/><stop offset=".5" stop-color="#cf9a62"/><stop offset="1" stop-color="#a87240"/></linearGradient>
<linearGradient id="wall" x1="0" x2="1"><stop offset="0" stop-color="#8f3b2e"/><stop offset=".5" stop-color="#a5483a"/><stop offset="1" stop-color="#873629"/></linearGradient>
<linearGradient id="metal" x1="0" x2="1"><stop offset="0" stop-color="#7d868c"/><stop offset=".45" stop-color="#eef1f3"/><stop offset="1" stop-color="#6d757b"/></linearGradient>
<linearGradient id="metalh" x1="0" x2="0" y1="0" y2="1"><stop offset="0" stop-color="#8b949a"/><stop offset=".4" stop-color="#f1f4f5"/><stop offset="1" stop-color="#6d757b"/></linearGradient>
<linearGradient id="dark" x1="0" x2="0" y1="0" y2="1"><stop offset="0" stop-color="#17120f"/><stop offset="1" stop-color="#41332a"/></linearGradient>
<filter id="shadow" x="-10%" y="-10%" width="125%" height="125%"><feDropShadow dx="2" dy="3" stdDeviation="3" flood-opacity=".3"/></filter>
<marker id="arrow-red" viewBox="0 0 10 10" refX="7" refY="5" markerWidth="5" markerHeight="5" orient="auto-start-reverse"><path d="M0 0L10 5L0 10z" fill="#d32f2f"/></marker>
<marker id="arrow-white" viewBox="0 0 10 10" refX="7" refY="5" markerWidth="5" markerHeight="5" orient="auto-start-reverse"><path d="M0 0L10 5L0 10z" fill="#fff"/></marker>
</defs>"""


class Svg:
    def __init__(self, w, h, title):
        self.out = [f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {w} {h}" role="img" '
                    f'font-family="Segoe UI, Helvetica, Arial, sans-serif" font-size="14"><title>{escape(title)}</title>', DEFS,
                    f'<rect width="{w}" height="{h}" rx="12" fill="#fbfaf7"/>']

    def raw(self, s): self.out.append(s)

    def rect(self, x, y, w, h, fill="#fff", rx=4, stroke="none", extra=""):
        self.raw(f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="{rx}" fill="{fill}" stroke="{stroke}" {extra}/>')

    def circle(self, x, y, r, fill="#fff", stroke="none", sw=1):
        self.raw(f'<circle cx="{x}" cy="{y}" r="{r}" fill="{fill}" stroke="{stroke}" stroke-width="{sw}"/>')

    def path(self, d, stroke=BLACK, sw=2, fill="none", extra=""):
        self.raw(f'<path d="{d}" stroke="{stroke}" stroke-width="{sw}" fill="{fill}" stroke-linejoin="round" stroke-linecap="round" {extra}/>')

    def text(self, x, y, s, size=14, fill="#222", anchor="middle", bold=False):
        weight = ' font-weight="600"' if bold else ""
        self.raw(f'<text x="{x}" y="{y}" font-size="{size}" fill="{fill}" text-anchor="{anchor}"{weight}>{escape(s)}</text>')

    def wire(self, color, *pts):
        self.path("M" + "L".join(f"{x} {y}" for x, y in pts), "#fbfaf7", 6)  # Liseré : un croisement n'est pas une jonction
        self.path("M" + "L".join(f"{x} {y}" for x, y in pts), color, 2.6)

    def dot(self, x, y, color): self.circle(x, y, 4.5, color)

    def gnd(self, x, y):
        self.path(f"M{x} {y}v9M{x-11} {y+9}h22M{x-7} {y+14}h14M{x-3} {y+19}h6", BLACK, 2.2)

    def tag(self, x, y, s, color=RED):
        self.rect(x - 19, y - 10, 38, 20, color, 5)
        self.text(x, y + 5, s, 12, "#fff", bold=True)

    def resistor(self, x, y, vertical=False):
        rot = f' transform="rotate(90 {x} {y})"' if vertical else ""
        self.raw(f'<g{rot}><path d="M{x-24} {y}h48" stroke="#999" stroke-width="2.5"/><rect x="{x-16}" y="{y-6}" width="32" height="12" rx="5" fill="#e3c998" stroke="#a88d5a"/>'
                 f'<path d="M{x-9} {y-6}v12M{x-2} {y-6}v12M{x+4} {y-6}v12" stroke="#7a3b12" stroke-width="2.6"/><path d="M{x+11} {y-6}v12" stroke="#c9a227" stroke-width="2.6"/></g>')

    def save(self, name): Path(__file__).with_name(name).write_text("\n".join(self.out) + "\n</svg>\n", encoding="utf-8")


def board(s, x, y, w, h, color, optional=False):
    s.rect(x, y, w, h, color, 8, extra='filter="url(#shadow)"')
    for cx, cy in ((x + 9, y + 9), (x + w - 9, y + 9), (x + 9, y + h - 9), (x + w - 9, y + h - 9)):
        s.circle(cx, cy, 4, "#fbfaf7", "#c9b26a", 1.5)
    if optional:
        s.rect(x - 7, y - 7, w + 14, h + 14, "none", 12, "#888", 'stroke-dasharray="6 5" stroke-width="1.5"')


def pad(s, x, y): s.circle(x, y, 5, "#d9b84a", "#8a6d1c", 1.2)


def lever_switch(s, x, y):
    """Fin de course à levier, bornes à droite."""
    s.rect(x, y, 74, 36, "#2b2b2b", 4, extra='filter="url(#shadow)"')
    s.path(f"M{x+8} {y}l56 -15", "#b8bfc4", 4)
    s.circle(x + 66, y - 17, 7, "url(#metal)", "#666")
    s.circle(x + 12, y + 26, 4, "#fbfaf7"); s.circle(x + 58, y + 26, 4, "#fbfaf7")
    s.rect(x + 74, y + 5, 12, 6, "url(#metalh)", 1); s.rect(x + 74, y + 24, 12, 6, "url(#metalh)", 1)


def motor(s, x, y):
    s.rect(x, y, 96, 62, "url(#metalh)", 12, "#666", 'filter="url(#shadow)"')
    s.rect(x + 96, y + 10, 16, 42, "#c9a227", 3, "#8a6d1c")
    s.rect(x - 24, y + 26, 24, 10, "url(#metalh)", 2, "#666")
    s.text(x + 48, y + 38, "M", 24, "#444", bold=True)


def wiring(lang):
    fr = lang == "fr"
    t = (lambda a, b: a) if fr else (lambda a, b: b)
    s = Svg(1200, 1000, t("Schéma de câblage", "Wiring diagram"))
    s.text(600, 42, t("Câblage", "Wiring"), 26, bold=True)
    s.text(600, 68, t("ESP32 DevKit v4 vu de dessus, USB en bas. Pointillés : optionnel.", "ESP32 DevKit v4 seen from above, USB at the bottom. Dashed: optional."), 14, "#666")
    left = ["3V3", "EN", "VP", "VN", "34", "35", "32", "33", "25", "26", "27", "14", "12", "GND", "13", "D2", "D3", "CMD", "5V"]
    right = ["GND", "23", "22", "TX", "RX", "21", "GND", "19", "18", "5", "17", "16", "4", "0", "2", "15", "D1", "D0", "CLK"]
    L = {n: 190 + 30 * i for i, n in enumerate(left)}
    R = {n: 190 + 30 * i for i, n in reversed(list(enumerate(right)))}
    X1, X2 = 560, 740

    # --- Fils (sous les composants)
    s.wire(GREEN, (X1, L["32"]), (430, L["32"]), (430, 158), (196, 158))
    s.wire(GREEN, (X1, L["33"]), (400, L["33"]), (400, 248), (196, 248))
    s.wire(GREEN, (X1, L["25"]), (370, L["25"]), (370, 340), (170, 340))
    for p, x in (("26", 465), ("27", 495), ("14", 525)):
        s.wire(BLUE, (X1, L[p]), (430, L[p]))
    for p, x in (("26", 465), ("27", 495), ("14", 525)):
        s.wire(BLACK, (x, L[p]), (x, 650)); s.dot(x, L[p], BLUE); s.resistor(x, 600, True)
    s.wire(BLACK, (465, 650), (525, 650)); s.dot(495, 650, BLACK); s.gnd(495, 650)
    s.text(495, 690, "3 × 10 kΩ", 12, "#444")
    s.wire(BROWN, (250, 480), (178, 480)); s.wire(BROWN, (250, 520), (178, 520))
    # Alimentation
    s.wire(RED, (180, 820), (290, 820))
    s.wire(RED, (330, 790), (330, 640))
    s.wire(RED, (268, 820), (268, 912), (478, 912), (478, 872)); s.dot(268, 820, RED)
    s.wire(RED, (530, 800), (530, L["5V"]), (X1, L["5V"]))
    # I2C
    s.wire(PURPLE, (X2, R["22"]), (940, R["22"]))
    s.wire(ORANGE, (X2, R["21"]), (890, R["21"]), (890, 280), (940, 280))
    s.wire(PURPLE, (790, R["22"]), (790, 935), (365, 935), (365, 880)); s.dot(790, R["22"], PURPLE)
    s.wire(ORANGE, (815, R["21"]), (815, 955), (390, 955), (390, 880)); s.dot(815, R["21"], ORANGE)
    # Buzzer et voyant
    s.wire(BLUE, (X2, R["19"]), (985, R["19"]))
    s.wire(BLUE, (X2, R["18"]), (850, R["18"]), (850, 520), (1000, 520))
    s.wire(BLACK, (1040, 520), (1085, 520)); s.gnd(1085, 520)

    # --- ESP32
    s.rect(X1 - 6, 165, X2 - X1 + 12, 595, "#1c1f22", 8, extra='filter="url(#shadow)"')
    s.rect(604, 175, 92, 150, "url(#metal)", 3, "#777")
    s.path("M612 188h76M612 188v14h12v-14M636 188v14h12v-14M660 188v14h12v-14M688 188v14", "#c9a227", 3)
    s.text(650, 252, "ESP32", 19, "#333", bold=True); s.text(650, 272, "WROOM-32", 12, "#444")
    s.rect(628, 420, 44, 44, "#0c0c0c", 3, "#444"); s.circle(636, 428, 2.5, "#555")
    for bx, lab in ((612, "EN"), (668, "BOOT")):
        s.rect(bx - 11, 675, 24, 20, "#cfd4d7", 3); s.circle(bx + 1, 685, 6, "#222"); s.text(bx + 1, 710, lab, 9, "#bbb")
    s.rect(622, 728, 56, 42, "url(#metal)", 4, "#777"); s.text(650, 754, "USB", 12, "#333", bold=True)
    used_l, used_r = {"3V3", "32", "33", "25", "26", "27", "14", "GND", "5V"}, {"22", "21", "19", "18"}
    for n, y in L.items():
        pad(s, X1, y); s.text(X1 + 11, y + 5, n, 12, "#fff" if n in used_l else "#777", "start", n in used_l)
    for i, n in enumerate(right):
        y = 190 + 30 * i
        pad(s, X2, y); s.text(X2 - 11, y + 5, n, 12, "#fff" if n in used_r else "#777", "end", n in used_r)
    s.wire(RED, (X1 - 6, L["3V3"]), (530, L["3V3"])); s.tag(512, L["3V3"], "3V3")
    s.wire(BLACK, (X1 - 6, L["GND"]), (545, L["GND"])); s.gnd(545, L["GND"])

    # --- Interrupteurs
    for y, lab in ((150, t("Fin de course haut", "Upper limit switch")), (240, t("Fin de course bas", "Lower limit switch"))):
        lever_switch(s, 110, y); s.wire(BLACK, (196, y + 27), (222, y + 27)); s.gnd(222, y + 27)
        s.text(98, y + 14, lab.rsplit(" ", 1)[0] if fr else lab.split(" ", 1)[0], 13, anchor="end", bold=True)
        s.text(98, y + 31, lab.rsplit(" ", 1)[1] if fr else lab.split(" ", 1)[1], 13, anchor="end", bold=True)
    s.rect(120, 326, 50, 50, "#2b2b2b", 6, extra='filter="url(#shadow)"'); s.circle(145, 351, 17, "#c62828", "#7f1515", 2); s.circle(140, 346, 6, "#ef7070")
    s.wire(BLACK, (170, 364), (222, 364)); s.gnd(222, 364)
    s.text(108, 348, t("Bouton", "Push"), 13, anchor="end", bold=True); s.text(108, 365, t("poussoir", "button"), 13, anchor="end", bold=True)

    # --- L298N et moteur
    board(s, 250, 446, 180, 194, "#b3261e")
    s.rect(290, 490, 95, 66, "#20262b", 3)
    for i in range(8): s.rect(294 + i * 11.5, 484, 5, 78, "#39434a", 1)
    s.text(338, 590, "L298N", 17, "#fff", bold=True)
    for p, lab in (("26", "ENA"), ("27", "IN1"), ("14", "IN2")):
        pad(s, 430, L[p]); s.text(410 if lab == "ENA" else 419, L[p] + (9 if lab == "ENA" else 5), lab, 11, "#fff", "end", True)
    s.rect(240, 465, 20, 72, "#1e6fb8", 2)
    for y, lab in ((480, "OUT1"), (520, "OUT2")): s.circle(250, y, 6, "url(#metal)", "#555"); s.text(264, y + (-11 if y == 480 else 21), lab, 11, "#fff", "start", True)
    s.rect(312, 628, 80, 20, "#1e6fb8", 2)
    for x, lab in ((330, "12V"), (372, "GND")): s.circle(x, 638, 6, "url(#metal)", "#555"); s.text(x, 622, lab, 11, "#fff", bold=True)
    s.wire(BLACK, (372, 648), (372, 662)); s.gnd(372, 662)
    motor(s, 66, 469)
    s.text(118, 556, t("Moteur 12 V ou vérin", "12 V motor or actuator"), 13, bold=True)

    # --- Alimentation, fusible, INA219, convertisseur
    s.rect(30, 775, 150, 90, "#3a3f44", 8, extra='filter="url(#shadow)"'); s.text(100, 812, "12 V", 22, "#fff", bold=True)
    s.text(100, 835, t("Alimentation", "Power supply"), 13, "#ddd"); s.text(168, 825, "+", 18, "#ff8a80", bold=True); s.text(168, 856, "−", 18, "#fff", bold=True)
    s.wire(BLACK, (180, 850), (205, 850)); s.gnd(205, 850)
    s.rect(203, 811, 46, 18, "#e9f3f8", 8, "#78909c"); s.rect(201, 811, 10, 18, "url(#metalh)", 2); s.rect(241, 811, 10, 18, "url(#metalh)", 2); s.path("M211 820h30", "#888", 1.5)
    s.text(226, 802, t("Fusible", "Fuse"), 13, bold=True)
    board(s, 290, 790, 130, 90, "#5e35b1", True)
    s.text(364, 838, "INA219", 16, "#fff", bold=True)
    s.rect(281, 806, 18, 28, "#1e6fb8", 2); s.circle(290, 820, 6, "url(#metal)", "#555"); s.text(303, 812, "VIN+", 10, "#fff", "start", True)
    s.rect(316, 781, 28, 18, "#1e6fb8", 2); s.circle(330, 790, 6, "url(#metal)", "#555"); s.text(352, 803, "VIN−", 10, "#fff", "start", True)
    for x, lab in ((315, "VCC"), (340, "GND"), (365, "SCL"), (390, "SDA")): pad(s, x, 880); s.text(x, 868, lab, 9, "#fff", bold=True)
    s.wire(BLACK, (340, 886), (340, 962)); s.gnd(340, 962); s.wire(RED, (315, 886), (315, 893)); s.tag(312, 899, "3V3")
    s.rect(462, 800, 84, 72, "#1b5e9b", 6, extra='filter="url(#shadow)"'); s.circle(504, 836, 15, "#2b2b2b"); s.circle(504, 836, 8, "#b87333", "#7a4a1c", 2)
    s.text(478, 866, "12V", 10, "#fff", bold=True); s.text(530, 813, "5V", 10, "#fff", bold=True)
    s.wire(BLACK, (546, 850), (562, 850)); s.gnd(562, 850)
    s.text(580, 822, t("Convertisseur", "Step-down"), 13, anchor="start", bold=True); s.text(580, 839, t("12 V → 5 V", "converter 12 V → 5 V"), 13, anchor="start")

    # --- DS3231
    board(s, 940, 165, 190, 168, "#1565a8", True)
    s.circle(1065, 252, 46, "url(#metal)", "#666"); s.text(1065, 249, "CR2032", 11, "#444"); s.text(1065, 263, "3 V", 11, "#444")
    s.text(1065, 188, "DS3231", 14, "#fff", bold=True)
    for y, lab in ((220, "GND"), (250, "SCL"), (280, "SDA"), (310, "VCC")): pad(s, 940, y); s.text(952, y + 5, lab, 11, "#fff", "start", True)
    s.wire(BLACK, (934, 220), (912, 220), (912, 150), (890, 150)); s.gnd(890, 150)
    s.wire(RED, (940, 316), (940, 345)); s.tag(940, 356, "3V3")

    # --- Buzzer et voyant
    s.resistor(915, R["19"]); s.text(915, 389, "1 kΩ", 12, "#444")
    s.path("M985 384v32M985 393l20 -15M985 407l20 15", BLACK, 2.6); s.circle(993, 400, 24, "none", BLACK, 2)
    s.path("M996 415l9 7l-11 0z", BLACK, 1, BLACK)
    s.wire(BLACK, (1005, 378), (1005, 366), (1066, 366)); s.wire(BLACK, (1005, 422), (1005, 432)); s.gnd(1005, 432)
    s.text(1028, 420, "NPN", 12, "#444", "start"); s.text(1028, 435, "(2N2222)", 12, "#444", "start")
    s.wire(RED, (1118, 366), (1150, 366)); s.tag(1158, 366, "5V")
    s.circle(1092, 372, 28, "#1f1f1f"); s.circle(1092, 372, 7, "#555"); s.text(1092, 416, "Buzzer", 13, bold=True)
    s.resistor(925, 520); s.text(925, 508, "330 Ω", 12, "#444")
    s.path("M1000 536v-22a20 20 0 0 1 40 0v22z", "#8e1b1b", 1.5, "#ef5350"); s.rect(995, 534, 50, 7, "#c62828", 2); s.path("M1010 512a11 11 0 0 1 8 -9", "#ffcdd2", 3)
    s.text(1020, 562, t("Voyant", "LED"), 13, bold=True)

    # --- Légende
    s.rect(850, 610, 325, 350, "#fff", 8, "#ddd")
    s.text(868, 638, t("À respecter", "Important"), 16, anchor="start", bold=True)
    notes = t(["Retirer le cavalier ENA du L298N.", "Relier toutes les masses (GND) entre elles.",
               "Alimenter INA219 et DS3231 en 3,3 V, pas en 5 V.", "Régler le convertisseur à 5 V avant de le brancher.",
               "Sans INA219 : fusible relié au 12V du L298N.", "Résistances de 10 kΩ : côté L298N."],
              ["Remove the ENA jumper from the L298N.", "Connect all grounds (GND symbol) together.",
               "Power INA219 and DS3231 from 3.3 V, not 5 V.", "Set the converter to 5 V before connecting it.",
               "Without INA219: fuse wired to the L298N 12V.", "10 kΩ resistors: on the L298N side."])
    for i, n in enumerate(notes): s.circle(873, 658 + i * 25, 3, "#d32f2f"); s.text(884, 663 + i * 25, n, 12.5, anchor="start")
    colors = ((RED, t("alimentation +", "supply +")), (BLACK, "GND"), (GREEN, t("contacts", "switches")), (BLUE, t("commandes", "outputs")),
              (PURPLE, "SCL"), (ORANGE, "SDA"), (BROWN, t("moteur", "motor")))
    for i, (c, lab) in enumerate(colors):
        x, y = 870 + (i % 2) * 155, 840 + (i // 2) * 30
        s.path(f"M{x} {y}h30", c, 4); s.text(x + 40, y + 5, lab, 13, anchor="start")
    s.save(f"wiring.{lang}.svg")


def hen(s, x, y, k=1.0, flip=False):
    s.raw(f'<g transform="translate({x} {y}) scale({-k if flip else k} {k})">'
          '<path d="M-8 26v14m-6 0h12M8 26v14m-6 0h12" stroke="#e39a26" stroke-width="3" fill="none" stroke-linecap="round"/>'
          '<path d="M-34 -22C-46 -8 -36 26 -4 28C24 30 32 10 28 -10C27 -18 30 -26 26 -34C22 -44 8 -42 7 -30C5 -14 -14 -6 -34 -22z" fill="#c96f2c" stroke="#8a4513" stroke-width="1.5"/>'
          '<path d="M-22 0C-14 16 6 16 12 2C2 6 -10 4 -22 0z" fill="#a4541c"/><path d="M-34 -22c-8 -4 -12 -12 -10 -18c6 4 14 10 18 20z" fill="#7a3b12"/>'
          '<path d="M10 -39c-1 -8 5 -9 6 -4c2 -6 8 -4 7 1c5 -2 7 3 3 6z" fill="#d32f2f"/><path d="M27 -31l11 4l-11 4z" fill="#eaa52b"/><path d="M26 -23c5 2 4 9 0 9c-3 -1 -3 -6 0 -9z" fill="#d32f2f"/>'
          '<circle cx="19" cy="-31" r="2.6" fill="#1b1b1b"/></g>')


def coop(s, x, y, w, h, gap, door=True):
    """Façade avec ouverture 110 x 130 centrée ; gap : hauteur ouverte sous la porte. Retourne (gauche de porte, haut de porte)."""
    s.rect(x, y, w, h, "url(#wall)", 4, extra='filter="url(#shadow)"')
    for i in range(1, int(w // 30) + 1): s.path(f"M{x+i*30-4} {y}v{h}", "#6d2a20", 1.2)
    s.rect(x - 14, y + h, w + 28, 14, "#7fa35a", 4)
    ox, oy = x + w / 2 - 55, y + h - 130
    s.rect(ox - 7, oy - 7, 124, 137, "#f1e7d6", 2); s.rect(ox, oy, 110, 130, "url(#dark)", 0)
    dy = oy - gap
    if door: door_panel(s, ox, dy)
    for rx in (ox - 15, ox + 113): s.rect(rx, y + h - 262, 12, 262, "url(#metal)", 2, "#777")
    return ox, dy


def door_panel(s, ox, dy):
    s.rect(ox - 6, dy, 122, 130, "url(#wood)", 2, "#6b4522")
    for i in range(1, 5): s.path(f"M{ox-6+i*24.4:.0f} {dy}v130", "#7d5229", 1.3)
    for yy in (18, 98): s.rect(ox - 6, dy + yy, 122, 13, "#a87240", 1, "#6b4522")


def mini_switch(s, x, y, down=False):
    s.rect(x, y, 26, 15, "#2b2b2b", 2); s.path(f"M{x} {y + (12 if down else 3)}l-14 {6 if down else -6}", "#cfd6da", 3)


def doors(lang):
    t = (lambda a, b: a) if lang == "fr" else (lambda a, b: b)
    s = Svg(1200, 600, t("Types de porte", "Door types"))
    s.text(600, 40, t("Types de porte", "Door types"), 26, bold=True)
    names = [t("Moteur et crémaillère", "Motor and rack"), t("Moteur et corde", "Motor and rope"), t("Vérin électrique", "Linear actuator")]
    notes = [(t("Pousse et tire la porte.", "Pushes and pulls the door."), t("Obstacle détecté dans les deux sens.", "Obstacle detected both ways.")),
             (t("La porte descend par son poids.", "The door goes down by its weight."), t("Obstacle détecté à l'ouverture seulement.", "Obstacle detected when opening only.")),
             (t("Fins de course externes optionnelles", "External limit switches optional"), t("avec un INA219.", "with an INA219."))]
    for i in range(3):
        px = 20 + i * 393
        s.rect(px, 62, 374, 520, "#eef4f8", 10, "#d5dfe6")
        s.text(px + 187, 94, names[i], 19, bold=True)
        x, y = px + 47, 125
        ox, dy = coop(s, x, y, 280, 360, 70)
        by = y + 360
        if i == 0:
            s.rect(ox + 45, dy - 100, 16, 218, "url(#metal)", 1, "#666")
            for k in range(26): s.path(f"M{ox+61} {dy-97+k*8.2:.1f}l7 2v3l-7 2", "#555", 1, "#aab2b7")
            gx, gy = ox + 88, dy - 45
            for a in range(0, 360, 30): s.raw(f'<rect x="{gx-4}" y="{gy-25}" width="8" height="10" fill="#8a9298" stroke="#555" transform="rotate({a} {gx} {gy})"/>')
            s.circle(gx, gy, 19, "url(#metal)", "#555", 1.5); s.circle(gx, gy, 5, "#444")
            s.rect(gx + 10, gy - 16, 62, 32, "url(#metalh)", 8, "#555"); s.text(gx + 42, gy + 6, "M", 17, "#444", bold=True)
        elif i == 1:
            cx, cy = ox + 55, y + 30
            s.path(f"M{cx-15} {cy}V{dy+20}", "#e8d3a0", 4); s.path(f"M{cx+14} {cy-8}L{ox+140} {cy+62}", "#e8d3a0", 4)
            s.circle(cx, cy, 16, "url(#metal)", "#555", 1.5); s.circle(cx, cy, 5, "#444"); s.path(f"M{cx} {cy}V{y+4}", "#555", 5)
            s.path(f"M{cx-15} {dy+16}m-6 6a6 6 0 1 0 12 0a6 6 0 1 0 -12 0", "#555", 3)
            s.rect(ox + 126, cy + 52, 20, 32, "#e8d3a0", 2, "#a88d5a")
            for k in range(4): s.path(f"M{ox+126} {cy+58+k*7}h20", "#a88d5a", 1.5)
            s.rect(ox + 146, cy + 52, 42, 32, "url(#metalh)", 8, "#555"); s.text(ox + 167, cy + 74, "M", 17, "#444", bold=True)
        else:
            cx = ox + 55
            s.rect(cx - 5, dy - 62, 10, 84, "url(#metal)", 2, "#777"); s.rect(cx - 13, y + 8, 26, dy - 58 - y - 8, "#30363b", 5, "#111")
            s.rect(cx + 13, y + 14, 24, 56, "url(#metal)", 6, "#555"); s.text(cx + 25, y + 48, "M", 14, "#333", bold=True); s.circle(cx, dy + 24, 7, "url(#metal)", "#444", 1.5)
        mini_switch(s, ox + 131, by - 195); mini_switch(s, ox + 131, by - 24, True)
        s.path(f"M{ox-32} {dy+20}v84", RED, 4, extra='marker-start="url(#arrow-red)" marker-end="url(#arrow-red)"')
        hen(s, ox + 50, by - 32, .8)
        s.text(px + 187, 528, notes[i][0], 14.5); s.text(px + 187, 550, notes[i][1], 14.5)
    s.text(600, 573, t("Boîtiers noirs à droite : fins de course", "Black boxes on the right: limit switches"), 13, "#555")
    s.save(f"door-types.{lang}.svg")


def obstacle(lang):
    t = (lambda a, b: a) if lang == "fr" else (lambda a, b: b)
    s = Svg(1200, 440, t("Fermeture bloquée par un obstacle", "Closing blocked by an obstacle"))
    s.text(600, 40, t("Fermeture bloquée par un obstacle", "Closing blocked by an obstacle"), 24, bold=True)
    steps = [(110, 1, t("1. Fermeture", "1. Closing"), t("Une poule est sous la porte.", "A hen is under the door."), ""),
             (66, 0, t("2. Arrêt", "2. Stop"), t("Avec INA219 et seuil réglé : ≈ 1 s.", "With INA219 and threshold set: ≈ 1 s."), t("Sinon : fin de la durée max.", "Otherwise: max travel time.")),
             (125, -1, t("3. Réouverture", "3. Reopening"), t("La poule est libérée.", "The hen is freed."), ""),
             (55, 1, t("4. Nouvel essai", "4. New attempt"), t("Une minute après l'arrêt.", "One minute after the stop."), t("3 échecs : alerte DOOR_JAMMED.", "3 failures: DOOR_JAMMED alert."))]
    for i, (gap, way, title, l1, l2) in enumerate(steps):
        px = 14 + i * 296
        s.rect(px, 60, 284, 364, "#eef4f8", 10, "#d5dfe6")
        s.text(px + 142, 88, title, 17, bold=True)
        ox, dy = coop(s, px + 37, 104, 210, 250, gap, False)
        if i < 2: hen(s, ox + 52, 322, .75)
        door_panel(s, ox, max(dy, 104))
        if i == 2: hen(s, px + 232, 334, .75)
        if way: s.path(f"M{ox-30} {200 if way > 0 else 270}v{70 * way}", "#fff", 5, extra='marker-end="url(#arrow-white)"')
        else: s.raw(f'<path d="M{ox-44} 222l12 -12h17l12 12v17l-12 12h-17l-12 -12z" fill="{RED}" stroke="#fff" stroke-width="3"/>')
        s.text(px + 142, 392, l1, 13.5); s.text(px + 142, 411, l2, 13.5)
    s.save(f"obstacle.{lang}.svg")


for language in ("fr", "en"):
    wiring(language)
    doors(language)
    obstacle(language)
