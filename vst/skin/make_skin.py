import math
import re
#!/usr/bin/env python3
"""Generate the OxZygen MPC skin: artwork (Chromium via Playwright, Pillow) and layout.conf.

    python3 vst/skin/make_skin.py

Every coordinate lives here, so the baked artwork and MPC's live controls always line up. Writes:
  art/bg_player.png, art/bg_browse.png, art/bg_sound.png, art/bg_fx.png, art/bg_seq.png   tab backgrounds, 1280x628 (the plugin area)
  art/cat_*.png, art/row_*.png, art/pad_*.png        BROWSE's rows (off, lit) and the clear pads that take the taps
  art/knob48.png                                     knob filmstrip, 128 frames (light fixed, pointer and arc turn)
  art/vents.png                                      vents meter filmstrip: the chamber's gills at 24 glow levels
  art/chknob58.png                                   PLAYER knob filmstrip (aluminium skirt, black cap)
  art/seg_cat_*.png, art/seg_snd<n>_*.png, art/seg_oct_*.png   category, sound (n per row) and octave segments
  art/lbl_<sound>.png                                the three knob labels for each sound (a picture follows the sound)
  layout.conf

Coordinates are MPC screen pixels (1280x800). The plugin area is y=86..714, so backgrounds subtract 86.
MPC draws knob values live (Titillium Web) at cy + r + 2; names are baked here in Barlow Condensed (OFL, fonts/).
Re-run after any design change; the build (tools/build_port.sh) then turns layout.conf into the MPC skin.
"""
import base64
import io
import json
import os
import random

from PIL import Image
from playwright.sync_api import sync_playwright

HERE = os.path.dirname(os.path.abspath(__file__))
ART = os.path.join(HERE, "art")
FONTS = os.path.join(HERE, "fonts")
Y0 = 86                      # top of the plugin area
W, H = 1280, 628

# palette (the prototype's)
# Aluminum Cobalt: brushed aluminum panels, graphite machined knobs, cobalt accent, ice-blue lit readouts
BEZEL, PANEL, FG, DIM, LIVE, BRASS = "#b9bdc2", "#cfd2d6", "#15171a", "#4a4f56", "#1f6fff", "#d1a85c"
READ_BG, READ_TX = "#0b1424", "#7ff0ff"

# Themes (the "theme" parameter, picked on BROWSE): a panel and an accent each. The knob caps, readout boxes and LCDs
# stay; the accent lights knob rings and pointers, lit buttons and rows, the orb, the Z and every live text.
# Aluminum's art stays in art/; the others' in art/<key>/.
_DARK = """
.klabel, .title { color: %(fg)s !important; text-shadow: 0 1px 0 rgba(0,0,0,.7) !important; }
.heading, .synccap { color: %(dim)s !important; text-shadow: 0 1px 0 rgba(0,0,0,.7) !important; }
.heading::after, .rule { background: linear-gradient(90deg, rgba(%(hi)s,.22), transparent) !important; box-shadow: 0 1px 0 rgba(0,0,0,.5) !important; }
.grain { opacity: .9 !important; background-image: repeating-linear-gradient(0deg, rgba(%(hi)s,.045) 0 1px, rgba(0,0,0,.08) 1px 2px, transparent 2px 3px) !important;
  box-shadow: inset 0 1px 0 rgba(%(hi)s,.16), inset 0 -2px 6px rgba(0,0,0,.5) !important; }
.vbox { box-shadow: inset 0 2px 5px rgba(0,0,0,.95), 0 1px 0 rgba(%(hi)s,.14) !important; }
.lcd { box-shadow: inset 0 2px 6px rgba(0,0,0,.9), inset 0 0 0 1px rgba(0,0,0,.95), 0 0 0 2px rgba(0,0,0,.55), 0 0 0 3px rgba(%(hi)s,.16) !important; }
.well::before { opacity: .55; }
"""
THEMES = [
    dict(key="aluminum", name="ALUMINUM", dir="", acc="#1f6fff", acc_hi="#3b82ff", acc_lo="#1450c8", glow="31,111,255",
         ptr="#4d8dff", txt="#7ff0ff", txt_dim="#5a82aa", row_tx="#a9dcef", fg=FG, fg_shadow="rgba(255,255,255,.55)", orb_hue=0,
         ch=dict(bg1="#9aa1a8", bg2="#6b7178", back="#c9dcec", c1="#e2e6ea", c2="#a3aab1", w1="#d6dbe0", w2="#868d94", fl="#767c83",
                 pn1="#eef1f4", pn2="#b3b9bf", lb="#3d434a", val="#121417", hi="#eef2f5", edge="#f3f5f7", vent="120,190,255"),
         css=""),
    dict(key="green", name="GREEN", dir="green", acc="#19c27a", acc_hi="#3ee39a", acc_lo="#0f8f58", glow="25,194,122",
         ptr="#52f0a8", txt="#8cffc4", txt_dim="#4f9a77", row_tx="#b4f0d2", fg="#e6f3ec", fg_shadow="rgba(0,0,0,.7)", orb_hue=-60,
         ch=dict(bg1="#5f7a6a", bg2="#3a4d42", back="#b9e6c8", c1="#c3d6c8", c2="#7e9586", w1="#b3c8b9", w2="#5f7568", fl="#536a5c",
                 pn1="#d6e3d9", pn2="#93a99a", lb="#2c3a31", val="#0f1712", hi="#dfeae2", edge="#e4eee7", vent="90,230,150"),
         css=_DARK % {"fg": "#e6f3ec", "dim": "#9cc3ae", "hi": "200,255,225"} + """
body { background: radial-gradient(1300px 420px at 50% -80px, rgba(180,255,210,.16), transparent 70%),
  linear-gradient(180deg, #24493a, #17352a 55%, #0e241c) !important; }
.well { background: linear-gradient(180deg, #24463a, #1a372c 60%, #152e25) !important;
  box-shadow: inset 0 1px 0 rgba(200,255,225,.14), 0 0 0 1px rgba(0,20,10,.6), 0 6px 14px rgba(0,20,10,.4) !important; }
.bezel { background: radial-gradient(circle at 35% 28%, #b8dcc8, #4a7a62 55%, #1a3a2c) !important; }
"""),
    dict(key="navy", name="NAVY", dir="navy", acc="#e0a23e", acc_hi="#f2bd5e", acc_lo="#b37a22", glow="224,162,62",
         ptr="#ffc45e", txt="#ffd280", txt_dim="#a88a5c", row_tx="#f0dcb4", fg="#e8eefa", fg_shadow="rgba(0,0,0,.7)", orb_hue=165,
         ch=dict(bg1="#2c3e5c", bg2="#18233a", back="#8fb8ff", c1="#53678c", c2="#26344f", w1="#475b80", w2="#1c2840", fl="#1a253b",
                 pn1="#5b6f94", pn2="#2f3e5c", lb="#c4d0e2", val="#f2f6fb", hi="#5b6f94", edge="#6d82a8", vent="143,184,255"),
         css=_DARK % {"fg": "#e8eefa", "dim": "#9fb4d8", "hi": "200,220,255"} + """
body { background: radial-gradient(1300px 420px at 50% -80px, rgba(170,200,255,.22), transparent 70%),
  linear-gradient(180deg, #2c4470, #1c3058 55%, #121f3c) !important; }
.well { background: linear-gradient(180deg, #2a4068, #1f3256 60%, #192a4a) !important;
  box-shadow: inset 0 1px 0 rgba(200,220,255,.15), 0 0 0 1px rgba(0,0,20,.6), 0 6px 14px rgba(0,0,20,.4) !important; }
.bezel { background: radial-gradient(circle at 35% 28%, #b9cbea, #4f6a98 55%, #1f3156) !important; }
"""),
    dict(key="graphite", name="GRAPHITE", dir="graphite", acc="#8fa6bd", acc_hi="#b3c6d8", acc_lo="#5f7488", glow="159,178,198",
         ptr="#c3d3e3", txt="#dfe7ef", txt_dim="#8a96a2", row_tx="#cfd7df", fg="#e9ecef", fg_shadow="rgba(0,0,0,.7)", orb_hue=0,
         ch=dict(bg1="#5a5f65", bg2="#383c41", back="#e3e7eb", c1="#9aa0a6", c2="#5a5f65", w1="#8a9096", w2="#45494e", fl="#3e4247",
                 pn1="#b0b5bb", pn2="#6e7379", lb="#1d2024", val="#0c0d0f", hi="#a6abb1", edge="#b9bec4", vent="235,240,245"),
         css=_DARK % {"fg": "#e9ecef", "dim": "#aab2ba", "hi": "230,235,240"} + """
body { background: radial-gradient(1300px 420px at 50% -80px, rgba(230,235,240,.16), transparent 70%),
  linear-gradient(180deg, #4a4f55, #363a3f 55%, #26292d) !important; }
.well { background: linear-gradient(180deg, #474b51, #393d42 60%, #303338) !important;
  box-shadow: inset 0 1px 0 rgba(230,235,240,.14), 0 0 0 1px rgba(0,0,0,.6), 0 6px 14px rgba(0,0,0,.4) !important; }
.bezel { background: radial-gradient(circle at 35% 28%, #d4d8dc, #6e7379 55%, #2a2d31) !important; }
"""),
    dict(key="nebula", name="NEBULA", dir="nebula", acc="#ff8a2a", acc_hi="#ffa552", acc_lo="#c96316", glow="255,138,42",
         ptr="#ffa552", txt="#ffb46b", txt_dim="#a8774a", row_tx="#f3d2b0", fg="#eceef2", fg_shadow="rgba(0,0,0,.7)", orb_hue=0,
         ch=dict(bg1="#2a2b30", bg2="#141518", back="#7a4a22", c1="#3f4148", c2="#1d1e22", w1="#383a40", w2="#17181b", fl="#121316",
                 pn1="#3e4047", pn2="#222328", lb="#a8acb4", val="#f3f4f6", hi="#3e4047", edge="#4a4d55", vent="255,150,60"),
         css=_DARK % {"fg": "#eceef2", "dim": "#a8acb4", "hi": "255,220,190"} + """
body { background: radial-gradient(1300px 420px at 50% -80px, rgba(255,170,100,.10), transparent 70%),
  linear-gradient(180deg, #2a2b30, #1e1f23 55%, #141518) !important; }
.well { background: linear-gradient(180deg, #2c2e33, #222327 60%, #1b1c20) !important;
  box-shadow: inset 0 1px 0 rgba(255,220,190,.10), 0 0 0 1px rgba(0,0,0,.7), 0 6px 14px rgba(0,0,0,.5) !important; }
.bezel { background: radial-gradient(circle at 35% 28%, #6a6d74, #2a2c31 55%, #121316) !important; }
"""),
]

def _dark_theme(key, name, acc, acc_hi, acc_lo, glow, ptr, txt, txt_dim, row_tx, orb_hue, fg, dim, hi,
                body, well, bezel, lcd, ch):
    """A dark theme: its panel, bezel and LCD glass each take their own colour (the BROWSE page's boxes follow lcd)."""
    css = _DARK % {"fg": fg, "dim": dim, "hi": hi} + """
body { background: radial-gradient(1300px 420px at 50%% -80px, rgba(%(hi)s,.14), transparent 70%%),
  linear-gradient(180deg, %(b1)s, %(b2)s 55%%, %(b3)s) !important; }
.well { background: linear-gradient(180deg, %(w1)s, %(w2)s 60%%, %(w3)s) !important;
  box-shadow: inset 0 1px 0 rgba(%(hi)s,.14), 0 0 0 1px rgba(0,0,0,.6), 0 6px 14px rgba(0,0,0,.4) !important; }
.bezel { background: radial-gradient(circle at 35%% 28%%, %(z1)s, %(z2)s 55%%, %(z3)s) !important; }
.lcd, .vbox { background: %(lcd)s !important; }
""" % {"b1": body[0], "b2": body[1], "b3": body[2], "w1": well[0], "w2": well[1], "w3": well[2],
       "z1": bezel[0], "z2": bezel[1], "z3": bezel[2], "lcd": lcd, "hi": hi}
    return dict(key=key, name=name, dir=key, acc=acc, acc_hi=acc_hi, acc_lo=acc_lo, glow=glow, ptr=ptr, txt=txt,
                txt_dim=txt_dim, row_tx=row_tx, fg=fg, fg_shadow="rgba(0,0,0,.7)", orb_hue=orb_hue, ch=ch, css=css)

# the LCD glass of the themes already here (Aluminum keeps the navy)
LCD_GLASS = {"green": "#0b1d15", "graphite": "#15171a", "nebula": "#1b1a1e"}
for _t in THEMES:
    if _t["key"] in LCD_GLASS and _t["css"]:
        _t["css"] += ".lcd, .vbox { background: %s !important; }\n" % LCD_GLASS[_t["key"]]

THEMES += [
    _dark_theme("gold", "GOLD", "#f5c033", "#ffd45e", "#c99512", "245,192,51", "#ffd966", "#ffe08a", "#a68d4c", "#f7e6b8",
                188, "#f4f0e6", "#d9c98a", "240,220,160", body=("#4a3d18", "#362c10", "#251e0a"),
                well=("#4a3f1c", "#3a3015", "#2c240f"), bezel=("#efe0a8", "#8a7538", "#2d2510"), lcd="#1f1a0c",
                ch=dict(bg1="#7a6a3a", bg2="#4a4020", back="#f0dc90", c1="#b8a870", c2="#7d6f45", w1="#a09060", w2="#6a5e3a",
                        fl="#5e5232", pn1="#d8c98a", pn2="#98884f", lb="#3d3620", val="#15120a", hi="#efe3b0", edge="#f3e7bb",
                        vent="255,210,90")),
    _dark_theme("violet", "VIOLET", "#a46bff", "#bf8cff", "#7a44d6", "164,107,255", "#c39aff", "#d8bcff", "#7f66a8", "#e2d2f7",
                55, "#efeaf7", "#b8a6d8", "205,185,245", body=("#33234f", "#261a3c", "#1a1229"),
                well=("#362854", "#2a1e42", "#21183a"), bezel=("#cdb5ee", "#6a4e97", "#241a36"), lcd="#170f26",
                ch=dict(bg1="#6b5a8a", bg2="#3f3352", back="#d4bcf5", c1="#a895c4", c2="#6e5f8a", w1="#9a88b8", w2="#5f5278",
                        fl="#4f4366", pn1="#c9b6e6", pn2="#8e7db0", lb="#352b47", val="#120c1c", hi="#e4d6f7", edge="#eee5fb",
                        vent="190,140,255")),
    _dark_theme("crimson", "CRIMSON", "#ff3b4e", "#ff6470", "#c41f30", "255,59,78", "#ff6a78", "#ff9aa3", "#a25a62", "#f7c6cb",
                135, "#f5ecec", "#d9a0a6", "255,190,195", body=("#4a1620", "#361019", "#240a10"),
                well=("#4a1923", "#38121a", "#2c0d13"), bezel=("#e8aab0", "#8a3a44", "#2e1014"), lcd="#1c0a0d",
                ch=dict(bg1="#7a4a50", bg2="#4a2a30", back="#f2b5bb", c1="#b87a82", c2="#7a4850", w1="#a2646c", w2="#6a3e45",
                        fl="#5a343b", pn1="#d99ba2", pn2="#9a5d65", lb="#3f2528", val="#140708", hi="#f6d0d4", edge="#f8dcdf",
                        vent="255,80,100")),
    _dark_theme("amber", "AMBER", "#ff8c1a", "#ffaa45", "#d06a00", "255,140,26", "#ffb050", "#ffc27a", "#a87a48", "#f8dcbc",
                170, "#f3ede6", "#d9b48a", "248,210,170", body=("#4a2e14", "#36210e", "#24160a"),
                well=("#4a3018", "#382410", "#2b1c0c"), bezel=("#e9c79a", "#8d5f2c", "#2f1d0c"), lcd="#1e1208",
                ch=dict(bg1="#7d5a36", bg2="#4a331f", back="#f0c48a", c1="#b8895a", c2="#7a5b38", w1="#a17650", w2="#684c2f",
                        fl="#5a4129", pn1="#d9a870", pn2="#9a6e42", lb="#40301f", val="#150d05", hi="#f5d5ae", edge="#f8dfbc",
                        vent="255,150,50")),
]

TH = THEMES[0]   # the theme being drawn


def _hex_rgb(h):
    h = h.lstrip("#"); return (int(h[0:2], 16), int(h[2:4], 16), int(h[4:6], 16), 255)

def art(name, th=None):
    """A theme's art file, as layout.conf names it (relative to the skin folder)."""
    d = (th or TH)["dir"]
    return "art/%s%s" % (d + "/" if d else "", name)

VENT_LEVELS = 24                     # the vents' glow: 24 steps, cut from the PLAYER background (440 x 384 px each)
SEQ_BOXES = [("sq", "PATTERN", (260, 257, 620, 305)), ("sr", "RATE", (860, 257, 1220, 305))]   # 0.8.3: the sequencer's pickers, on its own SEQ page
SEQ_KNOBS = [("seq_gate", "Gate", 268, 566), ("seq_oct", "Octaves", 516, 566), ("seq_swing", "Swing", 764, 566),
             ("seq_accent", "Accent", 1012, 566)]   # and its knobs, in the lower panel
SEQ_HOLD = ("hd", "HOLD", (1036, 118, 1238, 150))   # Hold (latch): on the Sequencer panel's title row, as FX's SYNC
MIST = False  # mist off the gills: tried in 0.8.3, read as a smudge (a still picture per level cannot drift), so left out
VENT_BOX = (420, 236, 860, 620)       # x0, y0, x1, y1 (screen): between the wall panels, under the preset strip
GILLS = 14

# --- layout -------------------------------------------------------------------------------------------
# knob: (key, label, cx, cy, r, value text size, touch width)
PLAYER = {
    "headings": [("VOICE", 56, 374, 182), ("ATMOSPHERE", 906, 1224, 182)],
    "panels": [(30, 150, 400, 690), (880, 150, 1250, 690)],
    "knobs": [
        ("velocity", "Velocity", 125, 286), ("breath", "Breath", 325, 286),
        ("attack", "Attack", 125, 518), ("release", "Release", 325, 518),
        ("air", "Air", 955, 286), ("dark", "Filter", 1155, 286),
        ("lofi", "Lo-Fi", 955, 518), ("motion", "Motion", 1155, 518),
    ],
}
PLAYER_R, PLAYER_VS, PLAYER_BW = 58, 30, 150
# the preset strip under the wordmark: the name (live), prev / next pads at its ends
STRIP = (410, 178, 870, 222)           # x0, y0, x1, y1 (screen): ~16 px clear of the wordmark above and the orb's ticks (238) below
STRIP_PAD = 64                         # the arrow pads' width

# BROWSE page: categories on the left, that category's presets on the right (3 columns of 8; 25 px names: 8 of 400 are squeezed up to 6% by MPC, too little to see), one LCD each
CAT_BOX = (40, 182, 384, 682)          # the LCD panels (screen)
ROW_BOX = (404, 182, 1240, 682)
LIST_Y, LIST_TH, LIST_GAP = 228, 46, 8 # the first row's top, row height, gap (8 rows end at 228 + 8*46 + 7*8 = 652)
CAT_LIST = (52, LIST_Y, 320)                # the category grid, centred in its panel below the CATEGORY caption (0.8.4)           # x, y, width: 1 column
NCAT, CAT_COLS, NCAT_ROWS, CAT_TH, CAT_GAP = 16, 2, 8, LIST_TH, LIST_GAP   # ALL + 15 banks in two columns of 8, lined up with the preset rows
CAT_TS = 28   # bank names: SEQUENCES and SOUNDSCAPES, too long for it, have their own smaller text (catb_1/2: CATB_TS)
CATB_TS = (26, 24)   # SEQUENCES fits at 26; SOUNDSCAPES at 24 is narrowed ~8% by MPC (as the longest preset names), less jarring than 22
CAT_CW = (CAT_LIST[2] - (CAT_COLS - 1) * CAT_GAP) // CAT_COLS   # a category tile: 2 columns of 6, so the names stay big  # ALL + 11 categories (NOIR, ASTRO, GEMS, KEYS in 0.7.6): two columns of 6 rows, ending at 228 + 6*56 + 5*10 = 614
ROW_LIST = (416, LIST_Y, 812, 3)
ROW_TS = (28, 27, 26)   # the rows' three text layers: row_N, rowb_N, rowc_N (the engine puts each name on the biggest it fits:
                        # make_presets_h.py's PRESET_FIT, for ROW_ROOM = the rows' ttw)


def brighter(hexc, k):
    """hex colour mixed k of the way to white (Browse's text: easier to read standing over the MPC) -> "rrggbb"."""
    h = hexc.lstrip("#")
    r, g, b = (int(h[i:i + 2], 16) for i in (0, 2, 4))
    return "%02x%02x%02x" % tuple(int(c + (255 - c) * k) for c in (r, g, b))


def browse_layers(th, wh):
    """Browse's smaller text over the lists: rows at 27 / 26 px (rowb_N / rowc_N, blank unless the name needs it) and
    the two long bank names (catb_1 / catb_2). Same place and colour as the list's own text, left-aligned at its tx."""
    out = []
    x, y, w, cols = ROW_LIST
    rc = (w - (cols - 1) * LIST_GAP) // cols
    for layer, (pre, ts) in enumerate((("rowb", ROW_TS[1]), ("rowc", ROW_TS[2]))):
        for c in range(cols):
            for r in range(8):
                x0, y0 = x + c * (rc + LIST_GAP) + 10, y + r * (LIST_TH + LIST_GAP)
                out.append('readout cx=%d cy=%d w=%d h=%d label="" key=%s_%d box=0 tpad=0 tsize=%d tcolor=%s tweight=bold talign=left%s'
                           % (x0 + (rc - 12) // 2, y0 + LIST_TH // 2, rc - 12, LIST_TH, pre, c * 8 + r + 1, ts,
                              brighter(th["row_tx"], .55), wh))
    cx_, cy_, cw_ = CAT_LIST
    cell = (cw_ - CAT_GAP) // CAT_COLS
    for k, ts in enumerate(CATB_TS):   # banks 15 and 16: the second column's last two tiles
        c, r = divmod(14 + k, NCAT_ROWS)
        x0, y0 = cx_ + c * (cell + CAT_GAP) + 10, cy_ + r * (CAT_TH + CAT_GAP)
        out.append('readout cx=%d cy=%d w=%d h=%d label="" key=catb_%d box=0 tpad=0 tsize=%d tcolor=%s tweight=bold talign=left%s'
                   % (x0 + (cell - 12) // 2, y0 + CAT_TH // 2, cell - 12, CAT_TH, k + 1, ts, brighter(th["txt"], .25), wh))
    return out       # x, y, width, columns
ROW_COL_GAP = LIST_GAP              # the list widget uses one gap both ways
HEAD_Y = 132                          # the top bar's centre line (BROWSE, THEME)
HEAD_DIV = 172                        # the divider after BROWSE; the star and filter follow it
STAR_X = HEAD_DIV + 16 + 30           # the star (BROWSE | star filter), 60 px wide; the filter 66 px to its right
BTN_W, BTN_H = 60, 42                 # the star and filter buttons: rounded boxes
PG_W, PG_H = 52, 30                    # page up / down pads, top right of the presets panel
BR_R = 14                              # BROWSE's two small knobs (BANK under the categories, PRESET in the list header)
HEAD_W = 350                           # the list heading ("SOUNDSCAPES   29 PRESETS" fits at 26 px); the PRESET knob takes the room after it
THEME_BOX = (950, 110, 1234, 154)      # the theme picker, right of the THEME heading (screen; bigger in 0.8.3)
THEME_PAD = 44   # 58: 126 px x 128 frames = 16128 px; 59 hits the 16384 limit and drifts on the device

# SOUND page: slots A and B side by side, each a 610 x 600 panel
# categories and their sounds (must match params.json); SOUNDS is the derived a_sound/b_sound list, in order
CATS = ["Off", "Voices", "Winds", "Brass", "Strings", "Bells", "Synth", "Air", "Keys", "Mallets", "Pads", "World"]
PER = {"Voices": ["Choir", "Vowels"], "Winds": ["Flute", "Ocarina", "Sax", "Clarinet", "Oboe", "Bassoon", "Piccolo", "Recorder", "Tenor Sax"],
       "Brass": ["Horn", "Mute Trumpet", "Trombone", "Tuba"], "Strings": ["Sustain", "Tremolo", "Guitar", "Fiddle", "Double Bass"],
       "Bells": ["Church", "Tubular", "Vibes", "Bowed Vibes", "Glass", "Hand Bells"], "Synth": ["Pad", "Lead", "Brass"],
       "Air": ["Wind", "Texture", "Harmonica"], "Keys": ["Piano", "E-Piano", "Harp", "Harpsichord", "Organ"],
       "Mallets": ["Glock", "Chimes", "Kalimba", "Marimba", "Mbira", "Dan Tranh"],
       "Pads": ["Pad Synth", "Pad Dark", "Pad Breath", "Pad Glass", "Pad Sustain"],
       "World": ["Sitar", "Shehnai", "Balafon", "Frame Drum", "Gong", "Didgeridoo"]}   # short names on the segments (Glockenspiel, Hand Chimes)
SOUNDS = ["Off", "Choir", "Vowels", "Flute", "Ocarina", "Sax", "Clarinet", "Oboe", "Horn", "Mute Trumpet", "Trombone",
          "Strings", "Tremolo", "Church Bells", "Tubular", "Vibes", "Bowed Vibes", "Glass", "Synth Pad", "Synth Lead",
          "Synth Brass", "Dark Pad", "Wind", "Texture", "Harmonica", "Piano", "E-Piano", "Harp", "Glockenspiel", "Hand Chimes", "Kalimba", "Marimba",
          "Mbira", "Dan Tranh",
          "Pad Synth", "Pad Dark", "Pad Breath", "Pad Glass", "Pad Sustain",
          "Guitar", "Sitar", "Shehnai", "Balafon", "Frame Drum", "Gong",
          "Bassoon", "Piccolo", "Recorder", "Tenor Sax", "Tuba", "Fiddle", "Double Bass", "Harpsichord", "Organ", "Hand Bells", "Didgeridoo"]
WIND3 = ["Vibrato", "Breath", "Tone"]
KNOB_LABELS = {"Off": ["", "", ""], "Choir": ["Vowel", "Spread", "Attack"], "Vowels": ["Morph", "Formant", "Attack"],
               "Flute": WIND3, "Ocarina": WIND3, "Sax": WIND3, "Clarinet": WIND3, "Oboe": WIND3,
               "Horn": WIND3, "Mute Trumpet": WIND3, "Trombone": WIND3,
               "Strings": ["Ensemble", "Swell", "Tone"], "Tremolo": ["Ensemble", "Swell", "Tone"],
               "Church Bells": ["Strike", "Decay", "Shimmer"], "Tubular": ["Decay", "Shimmer", "Tone"],
               "Vibes": ["Decay", "Shimmer", "Tone"], "Bowed Vibes": ["Swell", "Shimmer", "Tone"],
               "Glass": ["Swell", "Shimmer", "Tone"], "Synth Pad": ["Cutoff", "Shape", "Chorus"], "Dark Pad": ["Cutoff", "Swell", "Chorus"], "Pad Synth": ["Cutoff", "Shape", "Chorus"], "Pad Dark": ["Cutoff", "Swell", "Chorus"],
               "Pad Breath": ["Cutoff", "Breath", "Chorus"], "Pad Glass": ["Swell", "Shimmer", "Tone"], "Pad Sustain": ["Ensemble", "Swell", "Tone"],
               "Synth Lead": ["Cutoff", "Glide", "Chorus"], "Synth Brass": ["Cutoff", "Bloom", "Chorus"],
               "Wind": ["Density", "Drift", "Width"], "Texture": ["Grain", "Pitch", "Smear"],
               "Harmonica": WIND3,   # winds: knob 1 is vibrato depth
               **{x: ["Decay", "Shimmer", "Tone"] for x in ("Piano", "E-Piano", "Harp", "Glockenspiel", "Hand Chimes", "Kalimba", "Marimba", "Mbira", "Dan Tranh",
                                                            "Guitar", "Sitar", "Balafon", "Frame Drum", "Gong", "Harpsichord", "Hand Bells")},
               "Shehnai": WIND3, "Organ": ["Swell", "Shimmer", "Tone"],
               **{x: WIND3 for x in ("Bassoon", "Piccolo", "Recorder", "Tenor Sax", "Tuba", "Fiddle", "Double Bass", "Didgeridoo")}}   # must match engine.c
SLOTS = [("a", "Sound A", 20, 100), ("b", "Sound B", 650, 100)]
CAT_SW, CAT_SH = 92, 40                # 6 x 2 grid of categories (11 of them: 6 in the top row, 5 below), 552 px wide
SND_ROW, SND_H = 560, 42               # a category's sounds share one row this wide
OCT_SW, OCT_SH = 80, 38                # five octave segments
SLOT_KNOB_DX, SLOT_KNOB_DY = 132, 448  # four knobs 132 px apart, centred in the panel, at y0 + 425
SLOT_R, SLOT_VS, SLOT_BW = 56, 32, 124
LBL_W, LBL_H = 3 * SLOT_KNOB_DX, 32    # the label strip under knobs 1-3


def slot_geom(x0, y0):
    cx = x0 + 305
    knobs = [(cx + int((i - 1.5) * SLOT_KNOB_DX), y0 + SLOT_KNOB_DY) for i in range(4)]
    return {"cat": (cx, y0 + 98), "snd": (cx, y0 + 228), "oct": (x0 + 360, y0 + 296), "oct_label": (x0 + 24, y0 + 296),
            "knobs": knobs}


SND_H2 = 38   # a sound row's height when a category's sounds take two rows


def snd_rows(names):
    """1 when every name fits its segment at the selector's 21 px on one row, else 2 (the row splits, the first one longer)."""
    from PIL import ImageFont
    f = ImageFont.truetype(os.path.join(HERE, "fonts", "BarlowCondensed-Bold.ttf"), 21)
    w = snd_sw(len(names)) - 12
    return 1 if all(f.getlength(seg_name(x)) + 1.05 * len(seg_name(x)) <= w for x in names) else 2


def snd_seg(names):
    """-> (art kind, segment width, segment height, rows) for a category's sound selector."""
    r = snd_rows(names)
    if r == 1:
        return "snd%d" % len(names), snd_sw(len(names)), SND_H, 1
    per = (len(names) + 1) // 2
    return "snd%dr2" % len(names), snd_sw(per), SND_H2, 2


def snd_sw(n):
    """Segment width for a row of n sounds (2 px gaps)."""
    return (SND_ROW - 2 * (n - 1)) // n


def slot_knobs():
    out = []
    for p, name, x0, y0 in SLOTS:
        g = slot_geom(x0, y0)
        for (cx, cy), k in zip(g["knobs"], ("k1", "k2", "k3", "level")):
            out.append(("%s_%s" % (p, k), "Level" if k == "level" else "", cx, cy))
    return out


def label_top(cy, r=SLOT_R, vs=SLOT_VS):
    """Where a knob's baked name sits: under MPC's live value (cy + r + 2, value_h tall), 5 px gap."""
    return cy + r + 2 + max(30, round(vs * 1.25)) + 5


FX = [("rv", "Reverb", ["Size", "Decay", "Mix"], 20, 100),
      ("dl", "Delay", ["Time", "Feedback", "Mix"], 650, 100),
      ("dr", "Drive / Tuning", ["Amount", "Tone", "Mix"], 20, 406),
      ("sb", "Sub / Output", ["Level", "Tune", "Drop"], 650, 406)]
FX_R, FX_VS, FX_BW = 56, 32, 116
# the Sync pickers (0.7.6), on the title row of their panel: a small LCD with < > like the theme picker (screen coords)
SYNC_BOXES = [("ds", "SYNC", (1036, 118, 1238, 150)), ("ms", "MOTION", (1036, 424, 1238, 456))]
# FX 2 (0.8.3): the sound's built-in shaping, each knob at 50 = as designed. Same wells as FX; FX 1 | FX 2 on the top-left title row
FX2 = [("env", "Envelope", [("env_decay", "Decay"), ("env_sustain", "Sustain")], 20, 100),
       ("vib", "Vibrato", [("vib_depth", "Depth"), ("vib_rate", "Rate"), ("at_depth", "Pressure")], 650, 100),   # Pressure: pad pressure
       ("flt", "Filter", [("flt_res", "Resonance"), ("flt_lfo", "LFO Depth"), ("flt_rate", "LFO Rate")], 20, 406),
       ("syn", "Synth", [("syn_detune", "Detune"), ("syn_sub", "Sub"), ("syn_fenv", "Filter Env")], 650, 406)]
WAVE_BOX = ("wv", "WAVE", (900, 424, 1238, 456))   # the synth's Wave picker (AS DESIGNED is long)
# FX and FX 2 are two Q-Link sub-pages of the FX tab (MPC's own: tap FX again for FX 2)
FX_PAGES = ("FX", "FX 2")
# each FX 2 panel's picture: a small LCD at its left (a filmstrip meter on an engine-quantised key), its knobs to the right
FX2_VIS = {"env": ("env_view", 36), "vib": ("vib_view", 25), "flt": ("flt_view", 25), "syn": ("wave_view", 4)}


def fx2_vis_box(p):
    for q, name, ks, x0, y0 in FX2:
        if q == p:
            return (x0 + 22, y0 + 100, x0 + (262 if len(ks) == 2 else 182), y0 + 220)


def fx2_knobs():
    out = []
    for p, name, ks, x0, y0 in FX2:
        xs = (360, 510) if len(ks) == 2 else (262, 392, 522)
        for (k, lab), dx in zip(ks, xs):
            out.append((k, lab, x0 + dx, y0 + 160))
    return out   # Motion: Sub / Output's row (Drive / Tuning's title is long)   # Sub / Output has 4 knobs 122 px apart


def fx_knobs():
    out = []
    for p, name, ks, x0, y0 in FX:
        n = len(ks) + (1 if p in ("sb", "dr") else 0)
        step = 610 // (n + 1)
        for i, k in enumerate(ks):
            out.append(("%s_%s" % (p, k.lower()), k, x0 + step * (i + 1), y0 + 160))
        if p == "sb":
            out.append(("master", "Output", x0 + step * n, y0 + 160))
        if p == "dr":   # A4 reference pitch, in Hz
            out.append(("a4", "A4 Tune", x0 + step * n, y0 + 160))
    return out


# --- artwork in Chromium ------------------------------------------------------------------------------
FONT_CSS = """
@font-face { font-family: 'BC'; font-weight: 600; src: url('file://%(f)s/BarlowCondensed-SemiBold.ttf'); }
@font-face { font-family: 'BC'; font-weight: 700; src: url('file://%(f)s/BarlowCondensed-Bold.ttf'); }
""" % {"f": FONTS}

DRAW_JS = r"""
const LIVE = '__LIVE__';
function knob(size, v) {
  // Graphite machined knob on the aluminum panel. In 100-unit space: value ring r 44-48, cap r 37, light from the
  // top left stays put (only the pointer and the arc move), so the 128 frames read as one object turning.
  const c = document.createElement('canvas'); c.width = c.height = size * 2;     // drawn at 2x, downsampled later
  const x = c.getContext('2d'); x.scale(size * 2 / 100, size * 2 / 100);
  const A = deg => deg * Math.PI / 180;
  // value track, then the cobalt arc with a soft glow
  x.lineCap = 'round'; x.lineWidth = 4.2;
  x.beginPath(); x.arc(50, 50, 45.5, A(135), A(405)); x.strokeStyle = 'rgba(20,24,30,.28)'; x.stroke();
  if (v > 0.002) {
    x.save(); x.shadowColor = 'rgba(31,111,255,.65)'; x.shadowBlur = 3;
    x.beginPath(); x.arc(50, 50, 45.5, A(135), A(135 + 270 * v)); x.strokeStyle = LIVE; x.stroke(); x.restore();
  }
  // shadow cast on the panel, then the dark skirt
  x.save(); x.shadowColor = 'rgba(0,0,0,.55)'; x.shadowBlur = 6; x.shadowOffsetY = 3;
  x.beginPath(); x.arc(50, 50, 39.5, 0, 2 * Math.PI); x.fillStyle = '#0c0d0f'; x.fill(); x.restore();
  // cap: machined graphite (a conic sheen like spun metal) with fine concentric turning marks
  const g = x.createConicGradient(A(-60), 50, 50);
  [[0, '#6a6f78'], [.12, '#2a2d33'], [.25, '#5a5f68'], [.38, '#1f2227'], [.5, '#62676f'], [.63, '#25282d'],
   [.76, '#575c64'], [.88, '#1d2025'], [1, '#6a6f78']].forEach(([o, col]) => g.addColorStop(o, col));
  x.beginPath(); x.arc(50, 50, 37, 0, 2 * Math.PI); x.fillStyle = g; x.fill();
  for (let r = 4; r < 37; r += 1.1) {
    x.beginPath(); x.arc(50, 50, r, 0, 2 * Math.PI);
    x.strokeStyle = (r * 7 | 0) % 2 ? 'rgba(255,255,255,.035)' : 'rgba(0,0,0,.05)'; x.lineWidth = .5; x.stroke();
  }
  // vertical shading over the sheen: lit from above
  const sh = x.createLinearGradient(0, 13, 0, 87);
  sh.addColorStop(0, 'rgba(255,255,255,.16)'); sh.addColorStop(.5, 'rgba(0,0,0,0)'); sh.addColorStop(1, 'rgba(0,0,0,.35)');
  x.beginPath(); x.arc(50, 50, 37, 0, 2 * Math.PI); x.fillStyle = sh; x.fill();
  // chamfer: a bright machined edge on top, dark below
  const ed = x.createLinearGradient(0, 13, 0, 87);
  ed.addColorStop(0, 'rgba(255,255,255,.55)'); ed.addColorStop(.45, 'rgba(255,255,255,.08)'); ed.addColorStop(1, 'rgba(0,0,0,.6)');
  x.beginPath(); x.arc(50, 50, 36.4, 0, 2 * Math.PI); x.strokeStyle = ed; x.lineWidth = 1.3; x.stroke();
  x.beginPath(); x.arc(50, 50, 37.6, 0, 2 * Math.PI); x.strokeStyle = 'rgba(0,0,0,.85)'; x.lineWidth = .8; x.stroke();
  // pointer: a lit cobalt line inset in the cap
  const d = A(135 + 270 * v), P = r => [50 + r * Math.cos(d), 50 + r * Math.sin(d)];
  const [a, b] = P(12), [e, f] = P(33);
  x.lineWidth = 3.6; x.beginPath(); x.moveTo(a, b + .7); x.lineTo(e, f + .7); x.strokeStyle = 'rgba(0,0,0,.7)'; x.stroke();
  x.save(); x.shadowColor = 'rgba(80,150,255,.9)'; x.shadowBlur = 3; x.lineWidth = 2.6;
  x.beginPath(); x.moveTo(a, b); x.lineTo(e, f); x.strokeStyle = '#4d8dff'; x.stroke(); x.restore();
  return c.toDataURL('image/png');
}

function knob2(size, v) {
  const c = document.createElement('canvas'); c.width = c.height = size * 2;
  const x = c.getContext('2d'); x.scale(size * 2 / 100, size * 2 / 100);
  const A = deg => deg * Math.PI / 180;
  x.lineCap = 'round'; x.lineWidth = 3.6;
  x.beginPath(); x.arc(50, 50, 46, A(135), A(405)); x.strokeStyle = 'rgba(0,0,0,.28)'; x.stroke();
  if (v > 0.002) {
    x.save(); x.shadowColor = 'rgba(31,111,255,.7)'; x.shadowBlur = 3;
    x.beginPath(); x.arc(50, 50, 46, A(135), A(135 + 270 * v)); x.strokeStyle = LIVE; x.stroke(); x.restore();
  }
  x.save(); x.shadowColor = 'rgba(0,0,0,.45)'; x.shadowBlur = 5; x.shadowOffsetY = 3;
  x.beginPath(); x.arc(50, 50, 40, 0, 2 * Math.PI); x.fillStyle = '#5b6067'; x.fill(); x.restore();
  // brushed aluminium skirt: a conic sheen, light from the top
  const s = x.createConicGradient(A(-90), 50, 50);
  [[0, '#f2f4f6'], [.15, '#9aa0a7'], [.3, '#dfe3e7'], [.5, '#7d838a'], [.7, '#d5d9de'], [.85, '#8f959c'], [1, '#f2f4f6']]
    .forEach(([o, col]) => s.addColorStop(o, col));
  x.beginPath(); x.arc(50, 50, 40, 0, 2 * Math.PI); x.fillStyle = s; x.fill();
  const sh = x.createLinearGradient(0, 10, 0, 90);
  sh.addColorStop(0, 'rgba(255,255,255,.25)'); sh.addColorStop(1, 'rgba(0,0,0,.35)');
  x.beginPath(); x.arc(50, 50, 40, 0, 2 * Math.PI); x.fillStyle = sh; x.fill();
  // matte black cap with a soft top light and a fine edge
  const g = x.createRadialGradient(42, 36, 2, 50, 50, 33);
  g.addColorStop(0, '#4a4f56'); g.addColorStop(.6, '#1e2125'); g.addColorStop(1, '#111315');
  x.beginPath(); x.arc(50, 50, 32, 0, 2 * Math.PI); x.fillStyle = g; x.fill();
  x.beginPath(); x.arc(50, 50, 32, 0, 2 * Math.PI); x.strokeStyle = 'rgba(0,0,0,.8)'; x.lineWidth = .9; x.stroke();
  x.beginPath(); x.arc(50, 50, 31.2, A(200), A(340)); x.strokeStyle = 'rgba(255,255,255,.18)'; x.lineWidth = .8; x.stroke();
  const d = A(135 + 270 * v), P = r => [50 + r * Math.cos(d), 50 + r * Math.sin(d)];
  const [a, b] = P(8), [e, f] = P(28);
  x.lineWidth = 3.4; x.beginPath(); x.moveTo(a, b + .6); x.lineTo(e, f + .6); x.strokeStyle = 'rgba(0,0,0,.7)'; x.stroke();
  x.lineWidth = 2.8; x.beginPath(); x.moveTo(a, b); x.lineTo(e, f); x.strokeStyle = '#eef1f4'; x.stroke();
  return c.toDataURL('image/png');
}

function rng(seed) { return () => { seed = (seed * 1664525 + 1013904223) >>> 0; return seed / 4294967296; }; }
// CRT pass over the orb's picture (device pixels): tube bulge, RGB convergence fringe, scanlines, phosphor
// triads, a slow rolling refresh band, faint flicker, and the darker tube edge. All loop with t (0..1).
function crt(x, W, C, R, t, level) {
  const src = x.getImageData(0, 0, W, W), s = src.data, out = x.createImageData(W, W), d = out.data;
  const roll = (t * W * 1.0) % W, flick = 1 + 0.035 * Math.sin(t * 2 * Math.PI * 3) + (level ? 0.04 : 0);
  const sample = (px, py, ch) => {
    px = Math.max(0, Math.min(W - 1, px | 0)); py = Math.max(0, Math.min(W - 1, py | 0));
    return s[(py * W + px) * 4 + ch];
  };
  for (let y = 0; y < W; y++) for (let xx = 0; xx < W; xx++) {
    const i = (y * W + xx) * 4, dx = (xx - C) / R, dy = (y - C) / R, r2 = dx * dx + dy * dy;
    if (r2 > 1.0) { d[i] = s[i]; d[i + 1] = s[i + 1]; d[i + 2] = s[i + 2]; d[i + 3] = s[i + 3]; continue; }
    const k = 1 - 0.10 * r2;                                    // bulge: the middle pushes toward you
    const sx = C + dx * k * R, sy = C + dy * k * R, fr = 2.5 + 4 * r2;   // fringe grows toward the edge
    let rr = sample(sx + fr, sy, 0), gg = sample(sx, sy, 1), bb = sample(sx - fr, sy, 2);
    const line = (y % 6) < 2 ? 0.38 : 1.12;                    // scanlines: 3 px pitch on screen, one px dark
    const tri = ((xx / 2) | 0) % 3, mask = 0.82;                 // phosphor triads, one screen px each
    const band = 1 + 0.22 * Math.exp(-Math.pow(((y - roll + W) % W) / 40 - 1, 2) * 3);   // rolling refresh
    const vig = 1 - 0.45 * Math.pow(r2, 1.6);
    const g = line * band * vig * flick * 1.3;                  // phosphor glow makes up for the dark lines
    rr *= g * (tri === 0 ? 1.12 : mask); gg *= g * (tri === 1 ? 1.12 : mask); bb *= g * (tri === 2 ? 1.12 : mask);
    const lift = 3 * vig;                                        // the tube is never quite black
    d[i] = Math.min(255, rr + lift); d[i + 1] = Math.min(255, gg + lift * 1.3); d[i + 2] = Math.min(255, bb + lift * 1.6);
    d[i + 3] = 255;
  }
  x.putImageData(out, 0, 0);
}

function orb(S, phase, phases, level) {
  const c = document.createElement('canvas'); c.width = c.height = S * 2;
  const x = c.getContext('2d'); x.scale(2, 2);
  const C = S / 2, R = 150, t = phase / phases;
  x.save(); x.beginPath(); x.arc(C, C, R, 0, 2 * Math.PI); x.clip();
  const body = x.createRadialGradient(C - 30, C - 40, 6, C, C, R);
  body.addColorStop(0, '#1c2634'); body.addColorStop(.55, '#0a0f17'); body.addColorStop(.92, '#04060a'); body.addColorStop(1, '#000');
  x.fillStyle = body; x.fillRect(0, 0, S, S);
  x.strokeStyle = 'rgba(160,200,220,.06)'; x.lineWidth = 1;          // faint facets, like cut crystal
  for (let i = 0; i < 6; i++) { const a = i * Math.PI / 3 + .3;
    x.beginPath(); x.moveTo(C + Math.cos(a) * R, C + Math.sin(a) * R); x.lineTo(C - Math.cos(a) * R * .2, C - Math.sin(a) * R * .2); x.stroke(); }
  // wisps: each one's life u = (t * m + o) mod 1, so the 17 frames loop without a seam
  const r = rng(7), N = level ? 22 : 14, base = level ? .5 : .26;
  x.lineCap = 'round';
  for (let k = 0; k < 22; k++) {
    const w = { x0: C + (r() - .5) * R * 1.0, rise: R * (.9 + r() * .6), A: 8 + r() * 22, wf: .6 + r() * 1.1,
                ph: r(), o: r(), m: r() < .3 ? 2 : 1, wd: .8 + r() * 1.6, drift: (r() - .5) * 40, hue: r() < .55 };
    if (k >= N) continue;
    const u = (t * w.m + w.o) % 1, env = Math.pow(Math.sin(Math.PI * u), 1.4);
    const pos = q => [w.x0 + w.A * Math.sin(2 * Math.PI * (w.wf * q + w.ph)) + w.drift * q, C + R * .62 - w.rise * q];
    const steps = 36, tail = .32, col = w.hue ? '92,200,255' : '138,127,230';
    let prev = null;
    for (let j = 0; j <= steps; j++) {
      const q = u - tail + tail * j / steps; if (q < 0) { prev = null; continue; }
      const p = pos(q);
      if (prev) { const f = j / steps;
        x.strokeStyle = 'rgba(' + col + ',' + (base * env * f).toFixed(3) + ')'; x.lineWidth = w.wd * (.4 + f * 1.3);
        x.beginPath(); x.moveTo(prev[0], prev[1]); x.lineTo(p[0], p[1]); x.stroke(); }
      prev = p;
    }
  }
  const core = x.createRadialGradient(C, C + 12, 0, C, C + 12, 90);
  core.addColorStop(0, 'rgba(92,200,255,' + (level ? .17 : .06) + ')'); core.addColorStop(1, 'rgba(92,200,255,0)');
  x.fillStyle = core; x.fillRect(0, 0, S, S);
  crt(x, S * 2, C * 2, R * 2, t, level);
  x.save(); x.translate(C - 54, C - 62); x.rotate(-.6);               // hard window reflection
  x.beginPath(); x.ellipse(0, 0, 32, 9, 0, 0, 2 * Math.PI); x.fillStyle = 'rgba(235,245,255,.18)'; x.fill(); x.restore();
  x.restore();
  x.beginPath(); x.arc(C, C, R - .5, 0, 2 * Math.PI); x.strokeStyle = 'rgba(255,255,255,.08)'; x.lineWidth = 1; x.stroke();
  // tick scale around the orb, lit while playing
  for (let i = 0; i < 60; i++) {
    const a = i * 6 * Math.PI / 180 - Math.PI / 2, major = i % 5 === 0;
    const r0 = 176, r1 = major ? 160 : 166;
    x.beginPath(); x.moveTo(C + Math.cos(a) * r0, C + Math.sin(a) * r0); x.lineTo(C + Math.cos(a) * r1, C + Math.sin(a) * r1);
    x.strokeStyle = level ? (major ? LIVE : 'rgba(92,200,255,.35)') : (major ? '#6b7588' : '#3a4352');
    x.lineWidth = major ? 1.8 : 1.2; x.lineCap = 'butt'; x.stroke();
  }
  return c.toDataURL('image/png');
}
""".replace("__LIVE__", LIVE)


def png(data_url):
    return Image.open(io.BytesIO(base64.b64decode(data_url.split(",", 1)[1]))).convert("RGBA")


def strip(frames, size):
    out = Image.new("RGBA", (size, size * len(frames)), (0, 0, 0, 0))
    for i, f in enumerate(frames):
        out.paste(f.resize((size, size), Image.LANCZOS), (0, i * size))
    return out


def seg_name(x):
    """A sound's name on its SOUND-page button: short enough for the plate at 21 px (the category is already shown)."""
    x = x.upper().replace("BOWED VIBES", "BOWED").replace("DAN TRANH", "ZITHER").replace("FRAME DRUM", "DRUM")
    return x[4:] if x.startswith("PAD ") else x


def seg_html(on, w, h):
    """A blank button plate, flat: a lit one is a soft accent tint with an accent hairline; an off one is a dark plate with a
    muted hairline. No gloss, no glow (the renderer writes the option name on it; skin.css sets the font)."""
    if not TH["dir"]:   # Aluminum is light: dark plates (like its LCD panels) so the white names read
        bg = TH["acc"] if on else "rgba(14,24,40,.82)"
        border = TH["acc_hi"] if on else "rgba(0,0,0,.35)"
    elif on:
        bg = "rgba(%s,.20)" % TH["glow"]
        border = TH["acc"]
    else:
        bg = "rgba(255,255,255,.035)"
        border = "rgba(255,255,255,.16)"
    # a 2 px clear margin keeps neighbouring plates apart; rounded corners (the radius scales down for short plates)
    r = min(10, h // 2 - 2)
    return ("<div style='width:%dpx;height:%dpx;box-sizing:border-box;padding:2px'>"
            "<div style='width:100%%;height:100%%;box-sizing:border-box;border:1px solid %s;border-radius:%dpx;"
            "background:%s'></div></div>" % (w, h, border, r, bg))


def labels_html(names):
    """Three knob names, centred under knobs 1-3 (a transparent strip a picture widget swaps per sound)."""
    cells = "".join("<div style='width:%dpx;text-align:center'>%s</div>" % (SLOT_KNOB_DX, n.upper()) for n in names)
    return ("<div style='display:flex;width:%dpx;height:%dpx;align-items:center;font:700 23px BC,sans-serif;"
            "letter-spacing:.14em;color:%s;text-shadow:0 1px 0 %s'>%s</div>" % (LBL_W, LBL_H, TH["fg"], TH["fg_shadow"], cells))


SKIN_CSS = """/* generated by make_skin.py: the selector's option names in the skin's condensed face */
@font-face { font-family: "BC"; font-weight: 600; src: url("fonts/BarlowCondensed-SemiBold.ttf"); }
@font-face { font-family: "BC"; font-weight: 700; src: url("fonts/BarlowCondensed-Bold.ttf"); }
.seg-tx { font-family: "BC", sans-serif; font-weight: 700; font-size: 21px; letter-spacing: 0.05em; text-transform: uppercase; white-space: nowrap; overflow: hidden; }
.seg-sheen { display: none; }
"""


def value_box(cx, cy, r, vs, width):
    """The dark readout behind MPC's live value, and where the baked name goes under it."""
    vh = max(30, round(vs * 1.25))
    top = cy + r + 2 - Y0
    return top, vh, ""   # no box: the value sits as plain text under the knob


def knob_block(key, label, cx, cy, r, vs, width, label_px):
    top, vh, box = value_box(cx, cy, r, vs, width)
    return box + ("<div class='klabel' style='left:%dpx;top:%dpx;width:200px;font-size:%dpx'>%s</div>"
                  % (cx - 100, top + vh + 5, label_px, label.upper()))


PAGE_CSS = """
%(fonts)s
* { margin: 0; padding: 0; box-sizing: border-box; }
/* brushed aluminum: a fine horizontal grain, a soft light from above, slightly darker toward the bottom */
body { width: 1280px; height: 628px; overflow: hidden; position: relative;
  background: radial-gradient(1300px 420px at 50%% -80px, rgba(255,255,255,.55), transparent 70%%),
    linear-gradient(180deg, #dfe2e5, #c4c8cc 55%%, #a9adb2); }
.grain { position: absolute; inset: 0; opacity: .55;
  background-image: repeating-linear-gradient(0deg, rgba(255,255,255,.10) 0 1px, rgba(0,0,0,.035) 1px 2px, transparent 2px 3px);
  box-shadow: inset 0 1px 0 rgba(255,255,255,.7), inset 0 -2px 6px rgba(0,0,0,.25); }
.vbox { position: absolute; background: %(READ_BG)s; border-radius: 5px;
  box-shadow: inset 0 2px 5px rgba(0,0,0,.85), 0 1px 0 rgba(255,255,255,.7), 0 -1px 0 rgba(0,0,0,.25); }
.klabel { position: absolute; text-align: center; font-family: BC, sans-serif; font-weight: 700; color: %(FG)s;
  letter-spacing: .14em; text-transform: uppercase; text-shadow: 0 1px 0 rgba(255,255,255,.55); }
.heading { position: absolute; display: flex; align-items: center; gap: 14px; font: 700 22px BC, sans-serif;
  letter-spacing: .3em; color: %(DIM)s; text-shadow: 0 1px 0 rgba(255,255,255,.6); }
.synccap { position: absolute; text-align: right; font: 700 22px BC, sans-serif; letter-spacing: .3em; color: %(DIM)s;
  text-shadow: 0 1px 0 rgba(255,255,255,.6); }
.heading::after { content: ""; flex: 1; height: 1px; background: linear-gradient(90deg, rgba(0,0,0,.25), transparent);
  box-shadow: 0 1px 0 rgba(255,255,255,.5); }
.heading.nl::after { display: none !important; }   /* BROWSE: a divider and the star and filter follow it, not a rule */
/* a recessed aluminum plate for each section, with four screws */
.well { position: absolute; border-radius: 8px;
  background: repeating-linear-gradient(0deg, rgba(255,255,255,.09) 0 1px, rgba(0,0,0,.03) 1px 2px, transparent 2px 3px),
    linear-gradient(180deg, #d7dade, #c3c7cb 60%%, #b6babf);
  box-shadow: inset 0 1px 0 rgba(255,255,255,.85), inset 0 -1px 0 rgba(0,0,0,.18), 0 0 0 1px rgba(0,0,0,.22),
    0 6px 14px rgba(0,0,0,.18); }
.well::before { content: ""; position: absolute; inset: 9px; pointer-events: none;   /* corner screws */
  background: radial-gradient(circle at 6px 6px, #f2f3f5 0 1.5px, #9a9fa6 3px, #5b6067 4.5px, transparent 5.5px) 0 0 / 12px 12px no-repeat,
    radial-gradient(circle at 6px 6px, #f2f3f5 0 1.5px, #9a9fa6 3px, #5b6067 4.5px, transparent 5.5px) 100%% 0 / 12px 12px no-repeat,
    radial-gradient(circle at 6px 6px, #f2f3f5 0 1.5px, #9a9fa6 3px, #5b6067 4.5px, transparent 5.5px) 0 100%% / 12px 12px no-repeat,
    radial-gradient(circle at 6px 6px, #f2f3f5 0 1.5px, #9a9fa6 3px, #5b6067 4.5px, transparent 5.5px) 100%% 100%% / 12px 12px no-repeat; }
.title { position: absolute; font: 700 26px BC, sans-serif; letter-spacing: .24em; color: %(FG)s; text-transform: uppercase;
  text-shadow: 0 1px 0 rgba(255,255,255,.6); }
.title b { color: var(--acc); font-weight: 700; text-shadow: 0 0 10px rgba(var(--glow),var(--zglow)); }
.lcd { position: absolute; border-radius: 10px; background: %(READ_BG)s;   /* tinted glass in a machined bezel */
  background-image: linear-gradient(180deg, rgba(255,255,255,.07), rgba(255,255,255,.015) 38%%, transparent 40%%),
    radial-gradient(120%% 90%% at 50%% 0%%, rgba(90,150,220,.10), transparent 70%%);
  box-shadow: inset 0 2px 6px rgba(0,0,0,.85), inset 0 0 0 1px rgba(0,0,0,.95),
    0 0 0 2px #7d838a, 0 0 0 3px rgba(0,0,0,.35), 0 1px 0 3px rgba(255,255,255,.55); }
.lcdcap { position: absolute; font: 700 18px BC, sans-serif; letter-spacing: .16em; color: #5a82aa; }
.arrow { position: absolute; width: 0; height: 0; border-top: 7px solid transparent; border-bottom: 7px solid transparent;
  filter: drop-shadow(0 0 4px rgba(64,170,255,.8)); }
.rule { position: absolute; height: 1px; background: linear-gradient(90deg, rgba(0,0,0,.22), transparent);
  box-shadow: 0 1px 0 rgba(255,255,255,.55); }
""" % {"fonts": FONT_CSS, "FG": FG, "DIM": DIM, "PANEL": PANEL, "LIVE": LIVE, "READ_BG": READ_BG}


def bg_player(level=0.0):
    """The chamber: a metal room in perspective, the gills on its back wall (lit by level, 0..1), the knobs on two
    wall panels. The vents meter is this picture at VENT_LEVELS levels, cut to VENT_BOX."""
    c = TH["ch"]
    Y = lambda y: y - Y0
    v = c["vent"]
    h = ["<div style='position:absolute;inset:0;background:radial-gradient(ellipse 34%% 48%% at 50%% 60%%,%s 0%%,%s 62%%,%s 100%%)'></div>"
         % (c["back"], c["bg1"], c["bg2"])]
    bx0, by0, bx1, by1 = 300, Y(170), 980, Y(660)   # the back wall
    h.append("<svg width='1280' height='628' style='position:absolute;left:0;top:0'>"
             "<defs><linearGradient id='ce' x1='0' y1='0' x2='0' y2='1'><stop offset='0' stop-color='%(c1)s'/><stop offset='1' stop-color='%(c2)s'/></linearGradient>"
             "<linearGradient id='wl' x1='0' x2='1'><stop offset='0' stop-color='%(w1)s'/><stop offset='1' stop-color='%(w2)s'/></linearGradient>"
             "<linearGradient id='wr' x1='1' x2='0'><stop offset='0' stop-color='%(w1)s'/><stop offset='1' stop-color='%(w2)s'/></linearGradient></defs>"
             "<polygon points='0,0 1280,0 %(bx1)d,%(by0)d %(bx0)d,%(by0)d' fill='url(#ce)'/>"
             "<polygon points='0,628 1280,628 %(bx1)d,%(by1)d %(bx0)d,%(by1)d' fill='%(fl)s'/>"
             "<polygon points='0,0 %(bx0)d,%(by0)d %(bx0)d,%(by1)d 0,628' fill='url(#wl)'/>"
             "<polygon points='1280,0 %(bx1)d,%(by0)d %(bx1)d,%(by1)d 1280,628' fill='url(#wr)'/>"
             "<rect x='%(bx0)d' y='%(by0)d' width='%(bw)d' height='%(bh)d' fill='none' stroke='%(edge)s' stroke-width='2'/>"
             "<g stroke='%(edge)s' stroke-opacity='.5'><line x1='0' y1='0' x2='%(bx0)d' y2='%(by0)d'/><line x1='1280' y1='0' x2='%(bx1)d' y2='%(by0)d'/>"
             "<line x1='0' y1='628' x2='%(bx0)d' y2='%(by1)d'/><line x1='1280' y1='628' x2='%(bx1)d' y2='%(by1)d'/></g>"
             "<g stroke='rgb(%(v)s)' stroke-opacity='.35' stroke-width='2'><line x1='420' y1='%(f1)d' x2='860' y2='%(f1)d'/>"
             "<line x1='390' y1='%(f2)d' x2='890' y2='%(f2)d'/><line x1='360' y1='%(f3)d' x2='920' y2='%(f3)d'/></g>"
             "</svg>" % dict(c, bx0=bx0, by0=by0, bx1=bx1, by1=by1, bw=bx1 - bx0, bh=by1 - by0, v=v,
                             f1=Y(676), f2=Y(692), f3=Y(708)))
    # the gills: deep slits cut in the back wall, the gas glowing through them with the sound
    gx0, gy0, gx1, gy1 = VENT_BOX
    gx0 += 40; gx1 -= 40; gy0 += 30; gy1 -= 46
    a = level
    h.append("<div style='position:absolute;left:%dpx;top:%dpx;width:%dpx;height:%dpx;border-radius:40px;"
             "background:radial-gradient(ellipse at 50%% 50%%,rgba(%s,%.3f),rgba(%s,0) 70%%)'></div>"
             % (gx0 - 40, Y(gy0) - 30, gx1 - gx0 + 80, gy1 - gy0 + 60, v, 0.08 + 0.55 * a, v))
    pitch = (gy1 - gy0) / GILLS
    for k in range(GILLS):
        y = Y(gy0) + round(k * pitch)
        h.append("<div style='position:absolute;left:%dpx;top:%dpx;width:%dpx;height:11px;border-radius:6px;"
                 "background:linear-gradient(180deg,#040506 0%%,rgba(%s,%.3f) 70%%,rgba(%s,%.3f) 100%%);"
                 "box-shadow:inset 0 2px 3px #000,0 1px 0 %s,0 0 %dpx rgba(%s,%.3f)'></div>"
                 % (gx0, y, gx1 - gx0, v, 0.05 + 0.9 * a, v, 0.02 + 0.6 * a, c["hi"], round(4 + 16 * a), v, 0.7 * a))
    if MIST and a > 0.02:   # mist: soft plumes drifting up off the lit gills, thicker and higher with the sound
        rnd = random.Random(7)
        for k in range(GILLS):
            y = Y(gy0) + round(k * pitch)
            for j in range(3):
                cx = gx0 + (gx1 - gx0) * (0.15 + 0.7 * rnd.random())
                w_, h_ = 90 + 120 * rnd.random(), 26 + 22 * rnd.random()
                rise = (6 + 26 * a) * (0.5 + rnd.random())
                op = a ** 1.4 * (0.10 + 0.08 * rnd.random())
                h.append("<div style='position:absolute;left:%dpx;top:%dpx;width:%dpx;height:%dpx;border-radius:50%%;"
                         "background:radial-gradient(ellipse at 50%% 60%%,rgba(%s,%.3f),rgba(%s,0) 70%%);filter:blur(%dpx)'></div>"
                         % (cx - w_ / 2, y - rise - h_ / 2, w_, h_, c["hi_rgb"] if "hi_rgb" in c else "235,242,250", op,
                            c["hi_rgb"] if "hi_rgb" in c else "235,242,250", round(6 + 6 * a)))
    # the wall panels and their knobs
    for x0, y0, x1, y1 in PLAYER["panels"]:
        h.append("<div style='position:absolute;left:%dpx;top:%dpx;width:%dpx;height:%dpx;border-radius:12px;"
                 "background:repeating-linear-gradient(0deg,rgba(255,255,255,.06) 0 1px,rgba(0,0,0,.03) 1px 2px,transparent 2px 3px),"
                 "linear-gradient(180deg,%s,%s);box-shadow:inset 0 1px 0 rgba(255,255,255,.8),inset 0 -1px 0 rgba(0,0,0,.35),"
                 "0 0 0 1px rgba(0,0,0,.25),0 10px 26px rgba(0,0,0,.4)'></div>" % (x0, Y(y0), x1 - x0, y1 - y0, c["pn1"], c["pn2"]))
        for sx, sy in ((x0 + 14, y0 + 14), (x1 - 14, y0 + 14), (x0 + 14, y1 - 14), (x1 - 14, y1 - 14)):
            h.append("<div style='position:absolute;left:%dpx;top:%dpx;width:9px;height:9px;border-radius:50%%;"
                     "background:radial-gradient(circle at 35%% 30%%,#f2f3f5,#9a9fa6 55%%,#4a4f56)'></div>" % (sx - 4, Y(sy) - 4))
    for text, x0, x1, y in PLAYER["headings"]:
        h.append("<div class='klabel' style='left:%dpx;top:%dpx;width:%dpx;font-size:20px;letter-spacing:.34em;color:%s !important;"
                 "text-shadow:none !important;text-align:%s'>%s</div>" % (x0, Y(y) - 12, x1 - x0, c["lb"], "left" if x0 < 640 else "right", text))
    for key, label, cx, cy in PLAYER["knobs"]:
        top = cy + PLAYER_R + 2 - Y0 + max(30, round(PLAYER_VS * 1.25))
        h.append("<div class='klabel' style='left:%dpx;top:%dpx;width:200px;font-size:24px;color:%s !important;text-shadow:none !important'>%s</div>"
                 % (cx - 100, top + 2, c["lb"], label.upper()))
    h.append(wordmark().replace("class='title' style='", "class='title' style='color:%s !important;text-shadow:none !important;" % c["lb"]))
    h.append(strip_html())
    return "".join(h)


def strip_html():
    """The preset strip: an LCD the width of the orb's bezel, ◀ and ▶ lit in its ends (MPC writes the name)."""
    x0, y0, x1, y1 = STRIP
    cy = (y0 + y1) // 2 - Y0
    big = "border-top-width:11px;border-bottom-width:11px"
    return ("<div class='lcd' style='left:%dpx;top:%dpx;width:%dpx;height:%dpx;border-radius:11px'></div>"
            "<div class='arrow' style='left:%dpx;top:%dpx;%s;border-right:17px solid %s'></div>"
            "<div class='arrow' style='left:%dpx;top:%dpx;%s;border-left:17px solid %s'></div>"
            % (x0, y0 - Y0, x1 - x0, y1 - y0, x0 + 22, cy - 11, big, TH["txt"], x1 - 39, cy - 11, big, TH["txt"]))


def wordmark():
    return ("<div class='title' style='left:0;width:1280px;top:%dpx;text-align:center;font-size:40px;"
            "letter-spacing:.24em;line-height:48px'>OX<b style='font-size:58px;vertical-align:-5px;"
            "letter-spacing:.18em'>Z</b>YGEN</div>" % (106 - Y0))


def bg_browse():
    h = ["<div class='grain'></div>"]   # no wordmark here: the top bar reads BROWSE | star filter
    h.append("<div class='heading nl' style='left:46px;top:%dpx;width:%dpx'>BROWSE</div>"
             % (HEAD_Y - Y0 - 12, HEAD_DIV - 12 - 46))
    h.append("<div class='rule' style='position:absolute;left:%dpx;top:%dpx;width:2px;height:30px'></div>" % (HEAD_DIV, HEAD_Y - Y0 - 15))
    h.append("<div class='heading' style='left:%dpx;top:%dpx;width:130px'>THEME</div>" % (THEME_BOX[0] - 140, HEAD_Y - Y0 - 12))
    # the theme picker: a small LCD with ◀ ▶ (MPC writes the theme's name)
    x0, y0, x1, y1 = THEME_BOX
    cy = (y0 + y1) // 2 - Y0
    h.append("<div class='lcd' style='left:%dpx;top:%dpx;width:%dpx;height:%dpx;border-radius:8px'></div>"
             "<div class='arrow' style='left:%dpx;top:%dpx;border-right:11px solid %s'></div>"
             "<div class='arrow' style='left:%dpx;top:%dpx;border-left:11px solid %s'></div>"
             % (x0, y0 - Y0, x1 - x0, y1 - y0, x0 + 14, cy - 7, TH["txt"], x1 - 25, cy - 7, TH["txt"]))
    for x0, y0, x1, y1 in (CAT_BOX, ROW_BOX):
        h.append("<div class='lcd' style='left:%dpx;top:%dpx;width:%dpx;height:%dpx'></div>" % (x0, y0 - Y0, x1 - x0, y1 - y0))
    h.append("<div class='lcdcap' style='left:%dpx;top:%dpx'>CATEGORY</div>" % (CAT_BOX[0] + 18, CAT_BOX[1] - Y0 + 14))
    # the page arrows, top right of the presets panel (pads on top take the taps)
    px = ROW_BOX[2] - 18 - 2 * PG_W
    for i, d in enumerate(("up", "down")):
        x, y = px + i * PG_W, CAT_BOX[1] - Y0 + 8
        tri = ("border-left:9px solid transparent;border-right:9px solid transparent;border-%s:11px solid %s" %
               ("bottom" if d == "up" else "top", TH["txt"]))
        h.append("<div style='position:absolute;left:%dpx;top:%dpx;width:0;height:0;%s;"
                 "filter:drop-shadow(0 0 4px rgba(64,170,255,.8))'></div>" % (x + PG_W // 2 - 9, y + PG_H // 2 - 6, tri))
    # column rules between the preset columns
    x, y, w, cols = ROW_LIST
    cw = (w - (cols - 1) * ROW_COL_GAP) // cols
    for c in range(1, cols):
        h.append("<div style='position:absolute;left:%dpx;top:%dpx;width:1px;height:%dpx;background:#1c2c46'></div>"
                 % (x + c * (cw + ROW_COL_GAP) - ROW_COL_GAP // 2, LIST_Y - Y0 - 4, 8 * LIST_TH + 7 * LIST_GAP + 8))
    return "".join(h)


def row_html(on, w, h, solid):
    """A list row's picture: nothing (off), or lit: a solid cobalt bar (the category) or a glowing outline (the preset)."""
    if not on:
        return "<div style='width:%dpx;height:%dpx'></div>" % (w, h)
    if solid:
        return ("<div style='width:%dpx;height:%dpx;box-sizing:border-box;border-radius:6px;"
                "background:linear-gradient(180deg,%s,%s 55%%,%s);"
                "box-shadow:inset 0 1px 0 rgba(255,255,255,.45)'></div>" % (w, h, TH["acc_hi"], TH["acc"], TH["acc_lo"]))
    return ("<div style='width:%dpx;height:%dpx;box-sizing:border-box;border-radius:6px;border:2px solid %s;"
            "background:rgba(%s,.28);box-shadow:inset 0 0 12px rgba(%s,.45)'></div>" % (w, h, TH["acc"], TH["glow"], TH["glow"]))


def bg_sound():  # noqa: E302
    h = ["<div class='grain'></div>"]
    for p, name, x0, y0 in SLOTS:
        g = slot_geom(x0, y0)
        h.append("<div class='well' style='left:%dpx;top:%dpx;width:610px;height:600px'></div>" % (x0, y0 - Y0))
        h.append("<div class='title' style='left:%dpx;top:%dpx'>SOUND <b>%s</b></div>" % (x0 + 30, y0 - Y0 + 18, p.upper()))
        h.append("<div class='rule' style='left:%dpx;top:%dpx;width:566px'></div>" % (x0 + 22, y0 - Y0 + 66))
        h.append("<div class='rule' style='left:%dpx;top:%dpx;width:566px'></div>" % (x0 + 22, y0 - Y0 + 178))
        lx, ly = g["oct_label"]
        h.append("<div class='heading' style='left:%dpx;top:%dpx;width:120px;font-size:20px'>OCTAVE</div>" % (lx, ly - Y0 - 12))
        h.append("<div class='rule' style='left:%dpx;top:%dpx;width:566px'></div>" % (x0 + 22, y0 - Y0 + 330))
        for i, (cx, cy) in enumerate(g["knobs"]):
            top, vh, box = value_box(cx, cy, SLOT_R, SLOT_VS, 96)
            h.append(box)
            if i == 3:   # Level is the same for every sound: baked; knobs 1-3 get a picture per sound
                h.append("<div class='klabel' style='left:%dpx;top:%dpx;width:200px;font-size:23px'>LEVEL</div>"
                         % (cx - 100, label_top(cy) - Y0))
    return "".join(h)


def picker_html(cap, box, capw=180):
    x0, y0, x1, y1 = box
    cy = (y0 + y1) // 2 - Y0
    return ("<div class='synccap' style='left:%dpx;top:%dpx;width:%dpx'>%s</div>"
            "<div class='lcd' style='left:%dpx;top:%dpx;width:%dpx;height:%dpx;border-radius:8px'></div>"
            "<div class='arrow' style='left:%dpx;top:%dpx;border-right:11px solid %s'></div>"
            "<div class='arrow' style='left:%dpx;top:%dpx;border-left:11px solid %s'></div>"
            % (x0 - capw - 16, cy - 11, capw, cap, x0, y0 - Y0, x1 - x0, y1 - y0, x0 + 14, cy - 7, TH["txt"], x1 - 25, cy - 7, TH["txt"]))


def bg_fx2():
    h = ["<div class='grain'></div>"]
    for p, name, ks, x0, y0 in FX2:
        h.append("<div class='well' style='left:%dpx;top:%dpx;width:610px;height:296px'></div>" % (x0, y0 - Y0))
        h.append("<div class='title' style='left:%dpx;top:%dpx'>%s</div>" % (x0 + 30, y0 - Y0 + 18, name))
        h.append("<div class='rule' style='left:%dpx;top:%dpx;width:566px'></div>" % (x0 + 22, y0 - Y0 + 66))
    for key, label, cx, cy in fx2_knobs():
        h.append(knob_block(key, label, cx, cy, FX_R, FX_VS, 96, 20))   # 20 px: RESONANCE / LFO DEPTH / LFO RATE side by side
    h.append(picker_html(WAVE_BOX[1], WAVE_BOX[2]))
    for p in FX2_VIS:   # the pictures' LCDs (the meters draw over them)
        x0, y0, x1, y1 = fx2_vis_box(p)
        h.append("<div class='lcd' style='left:%dpx;top:%dpx;width:%dpx;height:%dpx;border-radius:10px;background-image:none'></div>"
                 % (x0, y0 - Y0, x1 - x0, y1 - y0))   # flat: its 9 x 4 filmstrips stay small
    return "".join(h)


def bg_fx():
    h = ["<div class='grain'></div>"]
    for p, name, ks, x0, y0 in FX:
        h.append("<div class='well' style='left:%dpx;top:%dpx;width:610px;height:296px'></div>" % (x0, y0 - Y0))
        h.append("<div class='title' style='left:%dpx;top:%dpx'>%s</div>" % (x0 + 30, y0 - Y0 + 18, name))
        h.append("<div class='rule' style='left:%dpx;top:%dpx;width:566px'></div>" % (x0 + 22, y0 - Y0 + 66))
    for key, label, cx, cy in fx_knobs():
        h.append(knob_block(key, label, cx, cy, FX_R, FX_VS, 96, 23))
    for _, cap, (x0, y0, x1, y1) in SYNC_BOXES:
        cy = (y0 + y1) // 2 - Y0
        h.append("<div class='synccap' style='left:%dpx;top:%dpx;width:%dpx'>%s</div>"
                 "<div class='lcd' style='left:%dpx;top:%dpx;width:%dpx;height:%dpx;border-radius:8px'></div>"
                 "<div class='arrow' style='left:%dpx;top:%dpx;border-right:11px solid %s'></div>"
                 "<div class='arrow' style='left:%dpx;top:%dpx;border-left:11px solid %s'></div>"
                 % (x0 - 196, cy - 11, 180, cap, x0, y0 - Y0, x1 - x0, y1 - y0, x0 + 14, cy - 7, TH["txt"],
                    x1 - 25, cy - 7, TH["txt"]))
    return "".join(h)


def bg_seq():
    """SEQ: the sequencer. Top panel: the pattern and the step; bottom: gate and octave range."""
    h = ["<div class='grain'></div>"]
    for name, y0 in (("Sequencer", 100), ("Shape", 406)):
        h.append("<div class='well' style='left:20px;top:%dpx;width:1240px;height:296px'></div>" % (y0 - Y0))
        h.append("<div class='title' style='left:50px;top:%dpx'>%s</div>" % (y0 - Y0 + 18, name))
        h.append("<div class='rule' style='left:42px;top:%dpx;width:1196px'></div>" % (y0 - Y0 + 66))
    for key, label, cx, cy in SEQ_KNOBS:
        h.append(knob_block(key, label, cx, cy, FX_R, FX_VS, 96, 23))
    h.append(picker_html(SEQ_HOLD[1], SEQ_HOLD[2]))
    for _, cap, (x0, y0, x1, y1) in SEQ_BOXES:
        cy = (y0 + y1) // 2 - Y0
        h.append("<div class='synccap' style='left:%dpx;top:%dpx;width:%dpx'>%s</div>"
                 "<div class='lcd' style='left:%dpx;top:%dpx;width:%dpx;height:%dpx;border-radius:8px'></div>"
                 "<div class='arrow' style='left:%dpx;top:%dpx;border-right:11px solid %s'></div>"
                 "<div class='arrow' style='left:%dpx;top:%dpx;border-left:11px solid %s'></div>"
                 % (x0 - 196, cy - 11, 180, cap, x0, y0 - Y0, x1 - x0, y1 - y0, x0 + 14, cy - 7, TH["txt"],
                    x1 - 25, cy - 7, TH["txt"]))
    return "".join(h)


def vis_svg(p, i, w, h):
    """FX 2's pictures, frame i: the envelope (Decay x Sustain, 6 x 6), an LFO (Depth x Rate, 5 x 5), the wave (4)."""
    import math
    px, py = 12, 14
    x0, x1, y0, y1 = px, w - px, py, h - py
    ww, hh = x1 - x0, y1 - y0
    pts = []
    if p == "env":
        d, s_ = divmod(i, 6)
        sus = s_ / 5.0
        xa = x0 + 0.10 * ww                       # attack
        xr = x0 + 0.74 * ww                       # key up
        tau = (0.04 + 0.11 * d) * ww              # decay's time constant, in px
        pts = [(x0, y1), (xa, y0)]
        for k in range(1, 41):
            x = xa + (xr - xa) * k / 40.0
            lvl = sus + (1 - sus) * math.exp(-(x - xa) / tau)
            pts.append((x, y1 - lvl * hh))
        lr = pts[-1][1]
        for k in range(1, 21):                    # release
            x = xr + (x1 - xr) * k / 20.0
            pts.append((x, y1 - (y1 - lr) * math.exp(-4.0 * k / 20.0) + (0 if k < 20 else 0)))
        pts.append((x1, y1))
    elif p in ("vib", "flt"):
        dep, rate = divmod(i, 5)
        amp = (0.0, 0.18, 0.42, 0.7, 1.0)[dep] * hh / 2
        cyc = (0.75, 1.25, 2.0, 3.25, 5.0)[rate]
        for k in range(121):
            x = x0 + ww * k / 120.0
            pts.append((x, (y0 + y1) / 2 - amp * math.sin(2 * math.pi * cyc * k / 120.0)))
    else:                                         # the wave: two cycles
        for k in range(241):
            ph = (2.0 * k / 240.0) % 1.0
            if i in (0, 1):   # saw (as designed: the saw, with the pulse faint behind it)
                v = 1 - 2 * ph
            elif i == 2:
                v = 1.0 if ph < 0.5 else -1.0
            else:        # PWM: the pulse narrows from one cycle to the next
                v = 1.0 if ph < (0.5 if k < 120 else 0.22) else -1.0
            pts.append((x0 + ww * k / 240.0, (y0 + y1) / 2 - 0.82 * v * hh / 2))
    d_ = "M" + " L".join("%.1f %.1f" % q for q in pts)
    ghost = ""
    if p == "syn" and i == 0:   # as designed: each sound's own blend of saw and pulse (the pulse shown faint)
        g = []
        for k in range(241):
            ph = (2.0 * k / 240.0) % 1.0
            g.append((x0 + ww * k / 240.0, (y0 + y1) / 2 - 0.82 * (1.0 if ph < 0.5 else -1.0) * hh / 2))
        ghost = "<path d='M%s' fill='none' stroke='rgba(var(--glow),.45)' stroke-width='2' stroke-dasharray='5 4'/>" \
                % " L".join("%.1f %.1f" % q for q in g)
    mid = "<line x1='%d' y1='%.1f' x2='%d' y2='%.1f' stroke='rgba(var(--glow),.22)' stroke-width='1' stroke-dasharray='3 4'/>" \
          % (x0, (y0 + y1) / 2.0, x1, (y0 + y1) / 2.0) if p != "env" else ""
    fill = ("<path d='%s Z' fill='rgba(var(--glow),.18)'/>" % d_) if p == "env" else ""
    return ("<svg width='%d' height='%d' style='position:absolute;left:0;top:0;overflow:visible'>%s%s"
            "%s<path d='%s' fill='none' stroke='var(--acc)' stroke-width='3' stroke-linejoin='round' stroke-linecap='round'/></svg>"
            % (w, h, mid, fill, ghost, d_))


def hue_shift(img, deg):
    """The orb in another theme's colour: its hues turned by deg (alpha kept)."""
    if not deg:
        return img
    a = img.getchannel("A")
    h, sat, v = img.convert("RGB").convert("HSV").split()
    h = h.point(lambda x: (x + int(round(deg / 360.0 * 256))) % 256)
    out = Image.merge("HSV", (h, sat, v)).convert("RGB").convert("RGBA")
    out.putalpha(a)
    return out


def render_art():
    global TH
    os.makedirs(ART, exist_ok=True)
    tmp = os.path.join(ART, "_page.html")
    with sync_playwright() as pw:
        b = pw.chromium.launch()
        pg = b.new_page(viewport={"width": W, "height": H})
        for TH in THEMES:
            out = os.path.join(ART, TH["dir"]) if TH["dir"] else ART
            os.makedirs(out, exist_ok=True)
            var = ":root { --acc: %s; --glow: %s; --zglow: %s; }" % (TH["acc"], TH["glow"], ".35" if not TH["dir"] else ".55")

            def page(body):
                open(tmp, "w").write("<!doctype html><meta charset=utf-8><style>%s%s%s</style><body>%s</body>"
                                     % (PAGE_CSS, var, TH["css"], body))
                pg.goto("file://" + tmp)
                pg.evaluate("document.fonts.ready")
                pg.wait_for_timeout(150)

            # backgrounds
            for name, fn in (("player", bg_player), ("browse", bg_browse), ("sound", bg_sound), ("fx", bg_fx), ("fx2", bg_fx2), ("seq", bg_seq)):
                page(fn())
                Image.open(io.BytesIO(pg.screenshot())).convert("RGB").save(os.path.join(out, "bg_%s.png" % name), optimize=True)

            # FX 2's pictures: one page per frame (every picture at once), each picture cut from it into its strip
            nmax = max(n for _, n in FX2_VIS.values())
            cut = {p: [] for p in FX2_VIS}
            for i in range(nmax):
                over = ""
                for p, (_, n) in FX2_VIS.items():
                    x0, y0, x1, y1 = fx2_vis_box(p)
                    over += ("<div style='position:absolute;left:%dpx;top:%dpx;width:%dpx;height:%dpx'>%s</div>"
                             % (x0, y0 - Y0, x1 - x0, y1 - y0, vis_svg(p, min(i, n - 1), x1 - x0, y1 - y0)))
                page(bg_fx2() + over)
                shot = Image.open(io.BytesIO(pg.screenshot())).convert("RGB")
                for p, (_, n) in FX2_VIS.items():
                    if i < n:
                        x0, y0, x1, y1 = fx2_vis_box(p)
                        cut[p].append(shot.crop((x0, y0 - Y0, x1, y1 - Y0)))
            for p, fr in cut.items():
                ms = Image.new("RGB", (fr[0].width, fr[0].height * len(fr)))
                for k, f in enumerate(fr):
                    ms.paste(f, (0, k * f.height))
                ms.quantize(256, dither=Image.Dither.NONE).save(os.path.join(out, "vis_%s.png" % p), optimize=True)

            # filmstrips: knobs in the theme's accent; the orb drawn once and turned to the theme's hue
            page("")
            js = DRAW_JS if not TH["dir"] else DRAW_JS.replace(LIVE, TH["acc"]).replace("31,111,255", TH["glow"]).replace("80,150,255", TH["glow"]) \
                        .replace("#4d8dff", TH["ptr"])
            pg.add_script_tag(content=js)
            for r in sorted({SLOT_R, FX_R}):
                sz = 2 * r + 10
                frames = [png(pg.evaluate("([s, v]) => knob2(s, v)", [sz, i / 127])) for i in range(128)]
                strip(frames, sz).save(os.path.join(out, "knob%d.png" % r), optimize=True)
            if not TH["dir"]:   # BROWSE's invisible controls: a clear strip, once (every theme points at it)
                from PIL import Image as _I
                csz = 2 * BR_R + 10
                strip([_I.new("RGBA", (csz, csz), (0, 0, 0, 0))] * 128, csz).save(os.path.join(out, "clear%d.png" % BR_R), optimize=True)
            sz = 2 * PLAYER_R + 10
            frames = [png(pg.evaluate("([s, v]) => knob2(s, v)", [sz, i / 127])) for i in range(128)]
            strip(frames, sz).save(os.path.join(out, "chknob%d.png" % PLAYER_R), optimize=True)
            # the vents: the chamber at each glow level, cut to VENT_BOX (opaque: MPC flattens pictures)
            x0, y0, x1, y1 = VENT_BOX
            vw, vh = x1 - x0, y1 - y0
            vs = Image.new("RGB", (vw, vh * VENT_LEVELS))
            for lv in range(VENT_LEVELS):
                page(bg_player(lv / (VENT_LEVELS - 1)))
                shot = Image.open(io.BytesIO(pg.screenshot(clip={"x": x0, "y": y0 - Y0, "width": vw, "height": vh}))).convert("RGB")
                vs.paste(shot, (0, lv * vh))
            vs.save(os.path.join(out, "vents.png"), optimize=True)
            page("")
            pg.add_script_tag(content=js)

            # selector segments
            sizes = [("cat", CAT_SW, CAT_SH), ("oct", OCT_SW, OCT_SH)] + \
                    sorted({snd_seg(v)[:3] for v in PER.values()})
            for kind, w, h in sizes:
                for on in (0, 1):
                    pg.set_content("<style>body{margin:0;background:transparent}</style>" + seg_html(on, w, h))
                    shot = pg.screenshot(clip={"x": 0, "y": 0, "width": w, "height": h}, omit_background=True)
                    Image.open(io.BytesIO(shot)).save(os.path.join(out, "seg_%s_%s.png" % (kind, "on" if on else "off")))

            # BROWSE's rows (off: the LCD; lit: a bar or an outline). MPC flattens a row's picture onto a solid colour,
            # so each is cut from the LCD it sits on (rows are 54 px apart, a multiple of the 3 px scanlines, so one cut
            # fits every row of a column)
            lcd = Image.open(os.path.join(out, "bg_browse.png")).convert("RGBA")
            for kind, x, w, solid, th_ in (("cat", CAT_LIST[0], CAT_CW, True, CAT_TH),
                                           ("row", ROW_LIST[0], row_col_w(), False, LIST_TH)):
                under = lcd.crop((x, LIST_Y - Y0, x + w, LIST_Y - Y0 + th_))
                for on in (0, 1):
                    pg.set_content("<style>body{margin:0;background:transparent}</style>" + row_html(on, w, th_, solid))
                    shot = Image.open(io.BytesIO(pg.screenshot(clip={"x": 0, "y": 0, "width": w, "height": th_},
                                                               omit_background=True))).convert("RGBA")
                    cut = under.copy()
                    cut.alpha_composite(shot)
                    cut.convert("RGB").save(os.path.join(out, "%s_%s.png" % (kind, "on" if on else "off")))

            # knob-name strips, one per sound. MPC flattens a picture onto a solid colour, so each is drawn onto the
            # panel it sits on (slot A's; slot B's panel is the same drawing 630 px to the right)
            g = slot_geom(*SLOTS[0][2:])
            lx, ly = g["knobs"][0][0] - SLOT_KNOB_DX // 2, label_top(g["knobs"][0][1]) - 3 - Y0
            panel = Image.open(os.path.join(out, "bg_sound.png")).convert("RGBA").crop((lx, ly, lx + LBL_W, ly + LBL_H))
            for snd in SOUNDS:
                pg.set_content("<style>%s body{margin:0;background:transparent}</style>%s" % (FONT_CSS, labels_html(KNOB_LABELS[snd])))
                pg.evaluate("document.fonts.ready")
                pg.wait_for_timeout(80)
                shot = pg.screenshot(clip={"x": 0, "y": 0, "width": LBL_W, "height": LBL_H}, omit_background=True)
                lab = Image.open(io.BytesIO(shot)).convert("RGBA")
                on = panel.copy()   # opaque: drawn with margin=0, over its own panel
                on.alpha_composite(lab)
                lab = on
                lab.save(os.path.join(out, "lbl_%s.png" % snd.lower()))
        TH = THEMES[0]
        for w, h in pad_sizes():   # the clear pads that take the taps (the same in every theme)
            Image.new("RGBA", (w, h), (0, 0, 0, 0)).save(os.path.join(ART, "pad_%dx%d.png" % (w, h)))
        # the BROWSE star: off in the text colour, lit in the accent (the star button's two pictures)
        from PIL import ImageDraw
        def _box(folder, name, icon, lit, edge, plate=False):
            """A BROWSE button: a slim rounded pill with a hairline edge and a soft tint; lit = accent edge, accent tint and icon.
            plate: a dark LCD plate under it (Aluminum's light top bar, like its theme picker)."""
            S = 4; w, h = BTN_W * S, BTN_H * S
            im = Image.new("RGBA", (w, h), (0, 0, 0, 0)); d = ImageDraw.Draw(im)
            if plate:
                d.rounded_rectangle((S, S, w - S, h - S), radius=9 * S, fill=(12, 22, 38, 255))
            rgb = edge[:3]
            fill = (rgb[0], rgb[1], rgb[2], 46) if lit else (rgb[0], rgb[1], rgb[2], 14)
            line = (rgb[0], rgb[1], rgb[2], 255 if lit else 120)
            d.rounded_rectangle((S, S, w - S, h - S), radius=9 * S, fill=fill, outline=line, width=S)
            icon(d, w, h, (rgb[0], rgb[1], rgb[2], 255 if lit else 170))
            im.resize((BTN_W, BTN_H), Image.LANCZOS).save(os.path.join(folder, name))
        def _star_icon(d, w, h, col):
            cx, cy, R = w / 2, h / 2, h * 0.22
            pts = [(cx + (R if k % 2 == 0 else R * 0.45) * math.sin(k * math.pi / 5),
                    cy - (R if k % 2 == 0 else R * 0.45) * math.cos(k * math.pi / 5)) for k in range(10)]
            d.polygon(pts, fill=col)
        def _funnel_icon(d, w, h, col):
            S = 4; m = h * 0.30
            pts = [(w / 2 - 7 * S, m), (w / 2 + 7 * S, m), (w / 2 + 2.5 * S, h / 2), (w / 2 + 2.5 * S, h - m), (w / 2 - 2.5 * S, h - m - 1.5 * S), (w / 2 - 2.5 * S, h / 2)]
            d.polygon(pts, fill=col)
        def _funnel(col, name, folder):   # the filter icon: a funnel
            S = 4; w, h = PG_W * S, PG_H * S; m = 4 * S
            pts = [(m, m), (w - m, m), (w / 2 + 3 * S, h / 2), (w / 2 + 3 * S, h - m), (w / 2 - 3 * S, h - 2 * S), (w / 2 - 3 * S, h / 2)]
            im = Image.new("RGBA", (w, h), (0, 0, 0, 0)); ImageDraw.Draw(im).polygon(pts, fill=col)
            im.resize((PG_W, PG_H), Image.LANCZOS).save(os.path.join(folder, name))
        # Aluminum and Navy: the off tiles are solid, the colour of the panel behind the list (like Green's), so no light box
        # shows. A transparent picture made the device fall back to its default light tile, so the colour is sampled instead.
        import statistics
        def _panel_rgb(folder):
            im = Image.open(os.path.join(folder, "bg_browse.png")).convert("RGB")
            def med(x0, y0, x1, y1):
                px = [im.getpixel((x, y)) for x in range(x0, x1, 3) for y in range(y0, y1, 3)]
                return tuple(int(statistics.median(p[i] for p in px)) for i in range(3))
            return med(CAT_LIST[0], CAT_LIST[1], CAT_LIST[0] + CAT_LIST[2], CAT_LIST[1] + 300)
        for folder in (ART, os.path.join(ART, "navy")):
            os.makedirs(folder, exist_ok=True)
            rgb = _panel_rgb(folder)
            Image.new("RGBA", (CAT_CW, CAT_TH), rgb + (255,)).save(os.path.join(folder, "cat_off.png"))
            Image.new("RGBA", (row_col_w(), LIST_TH), rgb + (255,)).save(os.path.join(folder, "row_off.png"))
        for th_ in THEMES:
            folder = os.path.join(ART, th_["dir"]) if th_["dir"] else ART
            os.makedirs(folder, exist_ok=True)
            # on the top bar, not the LCD: off in the theme's heading colour (BROWSE, THEME), lit in its accent
            m = re.search(r"\.heading, \.synccap \{ color: (#[0-9a-fA-F]{6})", th_["css"])
            head = _hex_rgb(m.group(1) if m else DIM)
            _box(folder, "star_off.png", _star_icon, None, head)
            _box(folder, "star_on.png", _star_icon, True, _hex_rgb(th_["acc"]))
            _box(folder, "filter_off.png", _funnel_icon, None, head)
            _box(folder, "filter_on.png", _funnel_icon, True, _hex_rgb(th_["acc"]))
            # the star is a 2-frame meter (off, lit) over a tap pad, as Sonix's favourite star: MPC redraws a meter by itself,
            # so it lights on the tap. Its frames carry the top bar they sit on (MPC flattens pictures)
            bar = Image.open(os.path.join(folder, "bg_browse.png")).convert("RGBA").crop(
                (STAR_X - BTN_W // 2, HEAD_Y - Y0 - BTN_H // 2, STAR_X + BTN_W // 2, HEAD_Y - Y0 + BTN_H // 2))
            for st in ("off", "on"):
                t = bar.copy(); t.alpha_composite(Image.open(os.path.join(folder, "star_%s.png" % st)).convert("RGBA"))
                t.convert("RGB").save(os.path.join(folder, "star_tile_%s.png" % st))
            ms = Image.new("RGB", (BTN_W, 2 * BTN_H))
            for k, st in enumerate(("off", "on")):
                ms.paste(Image.open(os.path.join(folder, "star_tile_%s.png" % st)), (0, k * BTN_H))
            ms.save(os.path.join(folder, "star_meter.png"))
            fbar = Image.open(os.path.join(folder, "bg_browse.png")).convert("RGBA").crop(
                (STAR_X + 66 - BTN_W // 2, HEAD_Y - Y0 - BTN_H // 2, STAR_X + 66 + BTN_W // 2, HEAD_Y - Y0 + BTN_H // 2))
            ms = Image.new("RGB", (BTN_W, 2 * BTN_H))
            for k, st in enumerate(("off", "on")):   # the filter: the same 2-frame meter over a tap pad
                t = fbar.copy(); t.alpha_composite(Image.open(os.path.join(folder, "filter_%s.png" % st)).convert("RGBA"))
                ms.paste(t.convert("RGB"), (0, k * BTN_H))
            ms.save(os.path.join(folder, "filter_meter.png"))
        b.close()
    os.remove(tmp)


def row_col_w():
    x, y, w, cols = ROW_LIST
    return (w - (cols - 1) * ROW_COL_GAP) // cols


def pad_sizes():
    return {(STRIP_PAD, STRIP[3] - STRIP[1]), (CAT_CW, CAT_TH), (row_col_w(), LIST_TH), (PG_W, PG_H),
            (THEME_PAD, THEME_BOX[3] - THEME_BOX[1]), (BTN_W, BTN_H)} | {(THEME_PAD, b[3] - b[1]) for *_, b in SEQ_BOXES + [SEQ_HOLD, WAVE_BOX] + SYNC_BOXES}


# --- layout.conf ----------------------------------------------------------------------------------------
def write_layout():
    open(os.path.join(HERE, "skin.css"), "w").write(SKIN_CSS)
    L = ["# generated by make_skin.py: edit that script, not this file",
         "theme_bg=c4c8cc", "theme_ink=eef3fa", "theme_ink_dim=7ff0ff", "theme_accent=1f6fff",
         "theme_seg_active_tx=ffffff", "art_css=skin.css",
         "qlinks_track = velocity,breath,attack,release,air,dark,lofi,motion,master", ""]

    def themed(fn):   # fn(th, when) -> lines, once per theme
        for n, th in enumerate(THEMES):
            L.extend(fn(th, " when=theme:%d" % n))

    def knob(th, w, key, label, cx, cy, r, vs, bw, chamber=False):
        # values in plain text under the knob: near-black on the light Aluminum panels, the theme's ink on dark ones
        tx = (th["ch"]["val"] if chamber or th["key"] == "aluminum" else th["txt"]).lstrip("#")
        return ('knob cx=%d cy=%d r=%d label="%s" key=%s strip=%s ns=0 vs=%d bw=%d ink=%s ink_dim=%s%s'
                % (cx, cy, r, label.upper() or key.upper(), key, art(("chknob%d.png" if chamber else "knob%d.png") % r, th), vs, bw, tx, tx, w))

    # PLAYER
    L.append("[tab PLAYER]")
    vx0, vy0, vx1, vy1 = VENT_BOX
    x0, y0, x1, y1 = STRIP
    cy, ph = (y0 + y1) // 2, y1 - y0
    themed(lambda th, w: ["art file=%s fit=stretch%s" % (art("bg_player.png", th), w),
                          "meter cx=%d cy=%d w=%d h=%d key=orb strip=%s frames=%d%s"
                          % ((vx0 + vx1) // 2, (vy0 + vy1) // 2, vx1 - vx0, vy1 - vy0, art("vents.png", th), VENT_LEVELS, w)] +
                         [knob(th, w, key, label, cx, cy_, PLAYER_R, PLAYER_VS, PLAYER_BW, chamber=True) for key, label, cx, cy_ in PLAYER["knobs"]] +
                         ['readout cx=640 cy=%d w=%d h=%d label="" key=p_name box=0 tsize=30 tcolor=%s tweight=bold%s'
                          % (cy, x1 - x0 - 2 * STRIP_PAD, ph - 4, th["txt"].lstrip("#"), w)])
    for key, cx in (("p_prev", x0 + STRIP_PAD // 2), ("p_next", x1 - STRIP_PAD // 2)):
        pad = "art/pad_%dx%d.png" % (STRIP_PAD, ph)
        L.append('button cx=%d cy=%d w=%d h=%d label="" key=%s img=%s img_on=%s' % (cx, cy, STRIP_PAD, ph, key, pad, pad))
    L.append('qlinks "PLAYER" = ' + ",".join(k for k, *_ in PLAYER["knobs"]))
    L.append("")

    # BROWSE
    L.append("[tab BROWSE]")
    rows_h = 8 * LIST_TH + 7 * LIST_GAP
    cx_, cy_, cw_ = CAT_LIST
    x, y, w, cols = ROW_LIST
    cw = row_col_w()
    hy = CAT_BOX[1] + 8 + PG_H // 2
    px = ROW_BOX[2] - 18 - 2 * PG_W
    tx0, ty0, tx1, ty1 = THEME_BOX
    tcy = (ty0 + ty1) // 2
    themed(lambda th, wh: [
        "art file=%s fit=stretch%s" % (art("bg_browse.png", th), wh),
        "list x=%d y=%d w=%d h=%d key=cat cols=%d rows=%d order=cols tap=no th=%d gap=%d tsize=%d tcolor=%s tweight=bold "
        "talign=left tx=10 ttw=%d img=%s img_on=%s%s" % (cx_, cy_, cw_, NCAT_ROWS * CAT_TH + (NCAT_ROWS - 1) * CAT_GAP, CAT_COLS, NCAT_ROWS, CAT_TH, CAT_GAP, CAT_TS, brighter(th["txt"], .25),
                                                  (cw_ - CAT_GAP) // CAT_COLS - 12, art("cat_off.png", th), art("cat_on.png", th), wh),
        "list x=%d y=%d w=%d h=%d key=row cols=%d rows=8 order=cols tap=no th=%d gap=%d tsize=%d tcolor=%s "
        "tweight=bold talign=left tx=10 ttw=%d img=%s img_on=%s%s" % (x, y, w, rows_h, cols, LIST_TH, LIST_GAP, ROW_TS[0],
                                                                  brighter(th["row_tx"], .55), (w - (cols - 1) * LIST_GAP) // cols - 12, art("row_off.png", th),
                                                                  art("row_on.png", th), wh),
        'readout cx=%d cy=%d w=%d h=%d label="" key=b_head box=0 tsize=26 tcolor=%s tweight=bold talign=left%s'
        % (ROW_BOX[0] + 18 + HEAD_W // 2, hy, HEAD_W, PG_H, brighter(th["txt_dim"], .2), wh),
        # BANK and PRESET: invisible controls (a clear picture, no name, no value) over empty space. MPC only lets the data
        # wheel and the Q-Link screen follow a parameter that some control on the page shows, so these give the two
        # Q-Links (bank, preset) their controls; a tap on them only selects them.
        'knob cx=%d cy=%d r=%d label="BANK" key=br_cat strip=art/clear%d.png ns=0 vs=0 bw=%d%s'
        % (cx_ + cw_ // 2, (cy_ + NCAT_ROWS * (CAT_TH + CAT_GAP) - CAT_GAP + CAT_BOX[3]) // 2, BR_R, BR_R, cw_, wh),
        'knob cx=%d cy=%d r=%d label="PRESET" key=br_preset strip=art/clear%d.png ns=0 vs=0 bw=%d%s'
        % ((ROW_BOX[0] + 18 + HEAD_W + 16 + px - 166) // 2, hy, BR_R, BR_R, (px - 166) - (ROW_BOX[0] + 18 + HEAD_W + 16), wh),
        # and the do-nothing control that fills BROWSE's other Q-Link slots (over the heading's text, which takes no taps)
        'knob cx=%d cy=%d r=%d label="-" key=br_none strip=art/clear%d.png ns=0 vs=0 bw=%d%s'
        % (ROW_BOX[0] + 18 + 40, hy, BR_R, BR_R, 2 * BR_R + 10, wh),
        # the star: a tap toggles the loaded preset in or out of STARRED; lit when it is starred
        'meter cx=%d cy=%d w=%d h=%d key=br_star strip=%s frames=2%s'
        % (STAR_X, HEAD_Y, BTN_W, BTN_H, art("star_meter.png", th), wh),
        # the filter, beside the star: lit when on, and the list shows only the starred presets
        'meter cx=%d cy=%d w=%d h=%d key=br_filter strip=%s frames=2%s'
        % (STAR_X + 66, HEAD_Y, BTN_W, BTN_H, art("filter_meter.png", th), wh),
        'readout cx=%d cy=%d w=150 h=%d label="" key=b_page box=0 tsize=26 tcolor=%s tweight=bold talign=right%s'
        % (px - 8 - 75, hy, PG_H, brighter(th["txt_dim"], .2), wh),
        'readout cx=%d cy=%d w=%d h=%d label="" key=th_name box=0 tsize=28 tcolor=%s tweight=bold%s'
        % ((tx0 + tx1) // 2, tcy, tx1 - tx0 - 2 * THEME_PAD, ty1 - ty0 - 4, th["txt"].lstrip("#"), wh)])
    themed(browse_layers)   # the smaller text layers, over the lists (under the tap pads below)
    pad = "art/pad_%dx%d.png" % (BTN_W, BTN_H)   # the star's tap pad, over its tile (as the bank tiles have)
    L.append('button cx=%d cy=%d w=%d h=%d label="" key=stpick img=%s img_on=%s' % (STAR_X, HEAD_Y, BTN_W, BTN_H, pad, pad))
    L.append('button cx=%d cy=%d w=%d h=%d label="" key=ftpick img=%s img_on=%s' % (STAR_X + 66, HEAD_Y, BTN_W, BTN_H, pad, pad))
    for r in range(NCAT):
        pad = "art/pad_%dx%d.png" % (CAT_CW, CAT_TH)
        L.append('button cx=%d cy=%d w=%d h=%d label="" key=cpick_%d img=%s img_on=%s'
                 % (cx_ + (r // NCAT_ROWS) * (CAT_CW + CAT_GAP) + CAT_CW // 2, cy_ + (r % NCAT_ROWS) * (CAT_TH + CAT_GAP) + CAT_TH // 2,
                    CAT_CW, CAT_TH, r + 1, pad, pad))
    for c in range(cols):
        for r in range(8):
            pad = "art/pad_%dx%d.png" % (cw, LIST_TH)
            L.append('button cx=%d cy=%d w=%d h=%d label="" key=rpick_%d img=%s img_on=%s'
                     % (x + c * (cw + LIST_GAP) + cw // 2, y + r * (LIST_TH + LIST_GAP) + LIST_TH // 2, cw, LIST_TH,
                        c * 8 + r + 1, pad, pad))
    for i, key in enumerate(("pg_prev", "pg_next")):
        pad = "art/pad_%dx%d.png" % (PG_W, PG_H)
        L.append('button cx=%d cy=%d w=%d h=%d label="" key=%s img=%s img_on=%s' % (px + i * PG_W + PG_W // 2, hy, PG_W, PG_H, key, pad, pad))
    for key, bx in (("th_prev", tx0 + THEME_PAD // 2), ("th_next", tx1 - THEME_PAD // 2)):
        pad = "art/pad_%dx%d.png" % (THEME_PAD, ty1 - ty0)
        L.append('button cx=%d cy=%d w=%d h=%d label="" key=%s img=%s img_on=%s' % (bx, tcy, THEME_PAD, ty1 - ty0, key, pad, pad))
    L.append("")

    # SOUND: a category's sounds follow <slot>_look (theme x 8 + category), the knob names <slot>_lbl (theme x 23 + sound)
    # one Q-Link group, as in the Odin 2 port: bank on the first knob, preset on the second. Every other slot holds br_none,
    # a control that does nothing: an empty slot ("-") keeps whatever that knob drove on the last page (device report,
    # Live II, 2026-11-26: knob 3 on BROWSE moved SOUND's A knob 3), so none is left empty.
    L.append('qlinks "BROWSE" = br_cat,br_preset' + ',br_none' * 14)
    L.append("[tab SOUND]")
    themed(lambda th, w: ["art file=%s fit=stretch%s" % (art("bg_sound.png", th), w)])
    for p, name, x0, y0 in SLOTS:
        g = slot_geom(x0, y0)
        themed(lambda th, w: [
            'enum_h cx=%d cy=%d label="" key=%s_cat options="%s" rows=2 sw=%d sh=%d img=%s img_on=%s%s'
            % (g["cat"][0], g["cat"][1], p, ",".join(x.upper() for x in CATS), CAT_SW, CAT_SH,
               art("seg_cat_off.png", th), art("seg_cat_on.png", th), w),
            'enum_h cx=%d cy=%d label="" key=%s_oct options="-2,-1,0,+1,+2" sw=%d sh=%d img=%s img_on=%s%s'
            % (g["oct"][0], g["oct"][1], p, OCT_SW, OCT_SH, art("seg_oct_off.png", th), art("seg_oct_on.png", th), w)])
        for n, th in enumerate(THEMES):
            for ci, c in enumerate(CATS[1:], 1):   # only the chosen category's sounds are shown
                kind, sw, sh, rows = snd_seg(PER[c])
                L.append('enum_h cx=%d cy=%d label="" key=%s_%s options="%s"%s sw=%d sh=%d img=%s img_on=%s when=%s_look:%d'
                         % (g["snd"][0], g["snd"][1] - ((sh + 2) // 2 if rows == 2 else 0), p, c.lower(),   # two rows: centred
                            ",".join(seg_name(x) for x in PER[c]), " rows=2" if rows == 2 else "", sw, sh,
                            art("seg_%s_off.png" % kind, th), art("seg_%s_on.png" % kind, th), p, n * len(CATS) + ci))
        (cx1, cy1) = g["knobs"][0]
        L.append('picture x=%d y=%d w=%d h=%d key=%s_lbl margin=0 files="%s"'
                 % (cx1 - SLOT_KNOB_DX // 2, label_top(cy1) - 3, LBL_W, LBL_H, p,
                    ",".join(art("lbl_%s.png" % x.lower(), th) for th in THEMES for x in SOUNDS)))
    themed(lambda th, w: [knob(th, w, key, label, cx, cy_, SLOT_R, SLOT_VS, SLOT_BW) for key, label, cx, cy_ in slot_knobs()])
    L.append('qlinks "SOUND" = ' + ",".join(k for k, *_ in slot_knobs()))
    L.append("")

    # FX: two Q-Link sub-pages, FX (the effects) and FX 2 (the sound's shaping): MPC's own, so a second tap on FX
    # shows FX 2. Each line is on one sub-page (banks=) and, for the art and the coloured controls, one theme (when=)
    L.append("[tab FX]")
    def picker_lines(th, w, boxes, tsize):
        return ['readout cx=%d cy=%d w=%d h=%d label="" key=%s_name box=0 tsize=%d tcolor=%s tweight=bold%s'
                % ((b[0] + b[2]) // 2, (b[1] + b[3]) // 2, b[2] - b[0] - 2 * THEME_PAD, b[3] - b[1] - 4, p, tsize,
                   th["txt"].lstrip("#"), w) for p, _, b in boxes]

    def picker_pads(boxes, w=""):
        out = []
        for p, _, (x0, y0, x1, y1) in boxes:
            pad = "art/pad_%dx%d.png" % (THEME_PAD, y1 - y0)
            for key, bx in ((p + "_prev", x0 + THEME_PAD // 2), (p + "_next", x1 - THEME_PAD // 2)):
                out.append('button cx=%d cy=%d w=%d h=%d label="" key=%s img=%s img_on=%s%s'
                           % (bx, (y0 + y1) // 2, THEME_PAD, y1 - y0, key, pad, pad, w))
        return out

    for n, th in enumerate(THEMES):
        w1, w2 = ' when=theme:%d banks="%s"' % (n, FX_PAGES[0]), ' when=theme:%d banks="%s"' % (n, FX_PAGES[1])
        L.append("art file=%s fit=stretch%s" % (art("bg_fx.png", th), w1))
        L.extend(knob(th, w1, key, label, cx, cy_, FX_R, FX_VS, FX_BW) for key, label, cx, cy_ in fx_knobs())
        L.extend(picker_lines(th, w1, SYNC_BOXES, 24))
        L.append("art file=%s fit=stretch%s" % (art("bg_fx2.png", th), w2))
        L.extend(knob(th, w2, key, label, cx, cy_, FX_R, FX_VS, FX_BW) for key, label, cx, cy_ in fx2_knobs())
        L.extend(picker_lines(th, w2, [WAVE_BOX], 24))
        for p, (key, frames) in FX2_VIS.items():   # the pictures: filmstrip meters on the engine's quantised keys
            x0, y0, x1, y1 = fx2_vis_box(p)
            L.append("meter cx=%d cy=%d w=%d h=%d key=%s strip=%s frames=%d%s"
                     % ((x0 + x1) // 2, (y0 + y1) // 2, x1 - x0, y1 - y0, key, art("vis_%s.png" % p, th), frames, w2))
    L.extend(picker_pads(SYNC_BOXES, ' banks="%s"' % FX_PAGES[0]))
    L.extend(picker_pads([WAVE_BOX], ' banks="%s"' % FX_PAGES[1]))
    # one Q-Link column (4 knobs, one press of the Q-Link button) per panel, top to bottom; "-" pads a 3-knob panel
    cols = []
    for p, *_ in FX:
        keys = [k for k, *_ in fx_knobs() if k.startswith(p + "_") or (p == "sb" and k == "master") or (p == "dr" and k == "a4")]
        cols += (keys + ["-"] * 4)[:4]
    L.append('qlinks "%s" = ' % FX_PAGES[0] + ",".join(cols))
    cols = []   # FX 2: one column per panel, as FX
    for p, name, ks, *_ in FX2:
        cols += ([k for k, _ in ks] + ["-"] * 4)[:4]
    L.append('qlinks "%s" label="FX" = ' % FX_PAGES[1] + ",".join(cols))   # shown as FX too (its id stays FX 2)
    L.append("")

    # SEQ
    L.append("[tab SEQ]")
    themed(lambda th, w: ["art file=%s fit=stretch%s" % (art("bg_seq.png", th), w)] +
                         [knob(th, w, key, label, cx, cy_, FX_R, FX_VS, FX_BW) for key, label, cx, cy_ in SEQ_KNOBS] +
                         ['readout cx=%d cy=%d w=%d h=%d label="" key=%s_name box=0 tsize=28 tcolor=%s tweight=bold%s'
                          % ((b[0] + b[2]) // 2, (b[1] + b[3]) // 2, b[2] - b[0] - 2 * THEME_PAD, b[3] - b[1] - 4, p,
                             th["txt"].lstrip("#"), w) for p, _, b in SEQ_BOXES] + picker_lines(th, w, [SEQ_HOLD], 24))
    L.extend(picker_pads([SEQ_HOLD]))
    for p, _, (x0, y0, x1, y1) in SEQ_BOXES:
        pad = "art/pad_%dx%d.png" % (THEME_PAD, y1 - y0)
        for key, bx in ((p + "_prev", x0 + THEME_PAD // 2), (p + "_next", x1 - THEME_PAD // 2)):
            L.append('button cx=%d cy=%d w=%d h=%d label="" key=%s img=%s img_on=%s'
                     % (bx, (y0 + y1) // 2, THEME_PAD, y1 - y0, key, pad, pad))
    L.append('qlinks "SEQ" = ' + ",".join(k for k, *_ in SEQ_KNOBS))
    open(os.path.join(HERE, "layout.conf"), "w").write("\n".join(L) + "\n")


def check_keys():
    """Every key the layout uses must exist in params.json (the build would fail later, less clearly)."""
    keys = {p["key"] for p in json.load(open(os.path.join(HERE, "..", "params.json")))["params"]}
    used = [k for k, *_ in PLAYER["knobs"]] + [k for k, *_ in slot_knobs()] + [k for k, *_ in fx_knobs()] + \
           ["orb", "a_cat", "b_cat", "a_oct", "b_oct", "a_look", "b_look", "a_lbl", "b_lbl", "theme", "th_name",
            "th_prev", "th_next"] + ["%s_%s" % (p, x) for p, *_ in SYNC_BOXES for x in ("prev", "next", "name")] + \
           ["%s_%s" % (p, x) for p, *_ in SEQ_BOXES + [SEQ_HOLD, WAVE_BOX] for x in ("prev", "next", "name")] + \
           [k for k, *_ in SEQ_KNOBS + fx2_knobs()] + [v for v, _ in FX2_VIS.values()] + \
           ["%s_%d" % (p, i) for p in ("rowb", "rowc") for i in range(1, 25)] + ["catb_1", "catb_2"] + \
           ["%s_%s" % (x, c.lower()) for x in "ab" for c in CATS[1:]] + \
           ["p_name", "p_prev", "p_next", "b_head", "b_page", "pg_prev", "pg_next"] + \
           ["cat_%d" % i for i in range(1, NCAT + 1)] + ["row_%d" % i for i in range(1, 25)] + \
           ["cpick_%d" % i for i in range(1, NCAT + 1)] + ["stpick", "ftpick"] + ["rpick_%d" % i for i in range(1, 25)]
    missing = [k for k in used if k not in keys]
    if missing:
        raise SystemExit("make_skin: keys not in params.json: %s" % ", ".join(missing))
    unused = sorted(keys - set(used))
    if unused:
        print("note: params with no control on screen:", ", ".join(unused))


if __name__ == "__main__":
    check_keys()
    write_layout()
    render_art()
    print("skin art and layout.conf written to", HERE)
