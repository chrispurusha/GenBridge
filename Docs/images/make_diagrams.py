#!/usr/bin/env python3
"""Draws the diagrams of Docs/playing-out.md into this folder. Run it after changing one: python3 make_diagrams.py"""
import os
from xml.sax.saxutils import escape

INK, SOFT, PAPER = "#1d2733", "#5b6877", "#f7f8fa"
OURS, OURS_LINE = "#dcebfb", "#2f78c4"        # GenBridge's own parts
PLAIN, PLAIN_LINE = "#ffffff", "#aab4c0"      # everybody else's
SOUND, QUIET = "#2f78c4", "#9aa5b1"
FONT = "-apple-system, 'Segoe UI', Helvetica, Arial, sans-serif"


class Picture:
    def __init__(self, width, height, title):
        self.size = (width, height)
        self.title = title
        self.parts = []

    def text(self, x, y, words, size=14, colour=INK, weight=400, anchor="middle"):
        self.parts.append(f'<text x="{x}" y="{y}" font-size="{size}" fill="{colour}" font-weight="{weight}" text-anchor="{anchor}">{escape(words)}</text>')

    def box(self, x, y, w, h, title, lines=(), ours=False, dashed=False):
        fill, line = (OURS, OURS_LINE) if ours else (PLAIN, PLAIN_LINE)
        dash = ' stroke-dasharray="6 4"' if dashed else ""
        self.parts.append(f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="9" fill="{fill}" stroke="{line}" stroke-width="1.5"{dash}/>')
        top = y + (h - (19 * len(lines))) / 2 + 5
        self.text(x + w / 2, top, title, 15, INK, 600)
        for i, words in enumerate(lines):
            self.text(x + w / 2, top + 19 * (i + 1), words, 13, SOFT)

    def frame(self, x, y, w, h, title):
        self.parts.append(f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="12" fill="#eceff3" stroke="#c9d0d8" stroke-width="1.5"/>')
        self.text(x + 16, y + 25, title, 15, INK, 600, "start")

    def arrow(self, points, sound=True, label=None, at=None):
        colour = SOUND if sound else QUIET
        dash = "" if sound else ' stroke-dasharray="5 5"'
        path = "M" + " L".join(f"{x} {y}" for x, y in points)
        self.parts.append(f'<path d="{path}" fill="none" stroke="{colour}" stroke-width="2.5"{dash} stroke-linejoin="round" marker-end="url(#{"sound" if sound else "quiet"})"/>')
        if label:
            self.text(at[0], at[1], label, 13, colour if sound else SOFT, 500)

    def save(self, name):
        w, h = self.size
        heads = "".join(
            f'<marker id="{i}" viewBox="0 0 10 10" refX="8" refY="5" markerWidth="6.5" markerHeight="6.5" orient="auto"><path d="M0 0 L10 5 L0 10 z" fill="{c}"/></marker>'
            for i, c in (("sound", SOUND), ("quiet", QUIET)))
        svg = (f'<svg xmlns="http://www.w3.org/2000/svg" width="{w}" height="{h}" viewBox="0 0 {w} {h}" role="img" font-family="{FONT}">\n'
               f"<title>{escape(self.title)}</title>\n<defs>{heads}</defs>\n"
               f'<rect width="{w}" height="{h}" rx="14" fill="{PAPER}"/>\n' + "\n".join(self.parts) + "\n</svg>\n")
        with open(os.path.join(os.path.dirname(os.path.abspath(__file__)), name), "w") as out:
            out.write(svg)


def play_out():
    p = Picture(900, 372, "GenBridge last on the main track plays the mix out of the sound card; the DAW's own device only keeps time")
    p.frame(240, 24, 400, 200, "Ableton Live")
    p.box(24, 112, 160, 84, "Synth or interface", ["its own rate and clock"])
    p.box(262, 62, 172, 54, "Other tracks")
    p.box(262, 134, 172, 72, "A track", ["GenBridge: Capture"], ours=True)
    p.box(478, 84, 142, 100, "Main track", ["GenBridge, last:", "Play out"], ours=True)
    p.box(704, 88, 172, 92, "Your sound card", ["its own rate and clock", "what you hear"])
    p.box(478, 282, 222, 66, "Live's audio device", ["silent: it only keeps time"], dashed=True)
    p.arrow([(184, 168), (256, 168)])
    p.arrow([(434, 89), (456, 89), (456, 118), (472, 118)])
    p.arrow([(434, 170), (456, 170), (456, 150), (472, 150)])
    p.arrow([(620, 134), (698, 134)])
    p.arrow([(549, 224), (549, 276)], sound=False)
    p.text(24, 300, "Blue: GenBridge, and the sound", 13, SOUND, 500, "start")
    p.text(24, 322, "Dashed: no sound. Any device will do here,", 13, SOFT, 400, "start")
    p.text(24, 341, "or GenBridge Clock", 13, SOFT, 400, "start")
    p.save("play-out.svg")


def through_monitor():
    p = Picture(900, 276, "The DAW plays to GenBridge Clock, and GenBridge Monitor takes it from GenBridge Clock Return to the sound card")
    p.box(24, 92, 164, 92, "Ableton Live", ["everything it plays,", "metronome and cue too"])
    p.frame(232, 24, 224, 228, "GenBridge Clock")
    p.box(250, 62, 188, 68, "GenBridge Clock", ["Live's output"], ours=True)
    p.box(250, 166, 188, 68, "GenBridge Clock Return", ["Monitor's input"], ours=True)
    p.box(508, 154, 164, 92, "GenBridge Monitor", ["matches the two clocks", "and rates"], ours=True)
    p.box(716, 154, 160, 92, "Your sound card", ["its own rate and clock", "what you hear"])
    p.arrow([(188, 112), (244, 112)])
    p.arrow([(344, 130), (344, 160)])
    p.arrow([(438, 200), (502, 200)])
    p.arrow([(672, 200), (710, 200)])
    p.save("clock-monitor.svg")


play_out()
through_monitor()
