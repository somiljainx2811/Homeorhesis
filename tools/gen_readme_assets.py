#!/usr/bin/env python3
"""Regenerates the animated SVG graphics in assets/ (banner, typing line, stats, flow, features, threat matrix).
Pure standard library:  python3 tools/gen_readme_assets.py"""
import os

OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "assets")
os.makedirs(OUT, exist_ok=True)
FONT = "Inter, 'Segoe UI', 'Noto Sans', Helvetica, Arial, sans-serif"
BG, CARD, CARD2, BORDER = "#131419", "#1A1C23", "#22242D", "#383C4A"
TXT, MUTED, FAINT = "#ECEEF4", "#A0A5B5", "#6B7082"
ACC, ACC2, VIO, GRN, AMB, RED, CYAN = "#5468F0", "#8EA3FF", "#9B6BFF", "#3ED68C", "#F5A525", "#F5606B", "#38C6D0"
RM = "@media (prefers-reduced-motion: reduce){*{animation:none!important}}"


def w(name, body):
    with open(os.path.join(OUT, name), "w", encoding="utf-8") as f:
        f.write(body)


def t(x, y, s, size=14, fill=TXT, weight=400, anchor="start", extra=""):
    s = s.replace("&", "&amp;").replace("<", "&lt;")
    return (f'<text x="{x}" y="{y}" text-anchor="{anchor}" font-size="{size}" font-weight="{weight}" fill="{fill}" '
            f'font-family="{FONT}" {extra}>{s}</text>')


def svg(width, height, inner, defs="", style=""):
    return (f'<svg xmlns="http://www.w3.org/2000/svg" xmlns:xlink="http://www.w3.org/1999/xlink" width="{width}" height="{height}" '
            f'viewBox="0 0 {width} {height}" role="img">\n<defs>{defs}</defs>\n<style>{RM}\n{style}</style>\n{inner}\n</svg>\n')


# ------------------------------------------------------------------------------------------------ banner
def banner():
    nodes = {  # id: (x, y, label, colour)
        "c": (790, 72, "Client", ACC2), "g": (910, 72, "Gateway", GRN), "w": (1030, 72, "WAF", AMB),
        "l": (910, 172, "Balancer", AMB), "a": (810, 272, "Service", RED), "b": (1030, 272, "Service", RED), "d": (1130, 172, "DB", CYAN),
        "x": (710, 172, "Botnet", RED),
    }
    edges = [("c", "g"), ("g", "w"), ("w", "l"), ("l", "a"), ("l", "b"), ("a", "d"), ("b", "d"), ("x", "g"), ("g", "l")]
    s = ['<rect width="1200" height="360" rx="26" fill="url(#bg)"/>',
         '<g filter="url(#blur)"><circle class="g1" cx="260" cy="120" r="150" fill="#5468F0" opacity=".35"/>'
         '<circle class="g2" cx="980" cy="260" r="170" fill="#9B6BFF" opacity=".26"/></g>',
         f'<rect x="1" y="1" width="1198" height="358" rx="25" fill="none" stroke="{BORDER}" stroke-width="2"/>']
    paths = []
    for i, (a, b) in enumerate(edges):
        ax, ay = nodes[a][0], nodes[a][1]
        bx, by = nodes[b][0], nodes[b][1]
        col = RED if a == "x" else "#4B5068"
        s.append(f'<path id="e{i}" d="M{ax},{ay} L{bx},{by}" stroke="{col}" stroke-width="2" fill="none" opacity=".8"/>')
        paths.append((i, RED if a == "x" else ACC2))
    for i, col in paths:
        for k in range(2):
            d = 2.6 + (i % 3) * 0.4
            s.append(f'<circle r="4.5" fill="{col}"><animateMotion dur="{d}s" begin="-{k * d / 2:.2f}s" repeatCount="indefinite"><mpath xlink:href="#e{i}"/></animateMotion>'
                     f'<animate attributeName="opacity" values="0;1;1;0" dur="{d}s" begin="-{k * d / 2:.2f}s" repeatCount="indefinite"/></circle>')
    for k, (x, y, lab, col) in nodes.items():
        s.append(f'<g class="nd" style="animation-delay:-{(x % 7) * 0.5:.1f}s"><rect x="{x - 34}" y="{y - 24}" width="68" height="48" rx="14" fill="{CARD}" stroke="{col}" stroke-width="2"/>'
                 f'<circle cx="{x}" cy="{y - 4}" r="8" fill="{col}" opacity=".35"/>' + t(x, y + 17, lab, 10.5, MUTED, 600, "middle") + '</g>')
    s.append('<g class="rise">' + t(64, 150, "Homeorhesis", 62, "url(#tg)", 800, extra='textLength="395" lengthAdjust="spacingAndGlyphs"')
             + t(66, 196, "Design, stress-test and break distributed systems", 24, MUTED)
             + t(66, 232, "11 COMPONENTS  ·  9 THREATS  ·  4 REQUEST MODES  ·  PNG / JPG / SVG", 15, FAINT, 400, extra='letter-spacing="1.1"') + '</g>')
    # equaliser bars (traffic)
    import random
    random.seed(7)
    x = 64.0
    for i in range(34):
        h = random.randint(14, 58)
        s.append(f'<rect class="wv" x="{x:.1f}" y="{316 - h}" width="9" height="{h}" rx="4.5" fill="url(#wg)" style="animation-duration:{1.1 + (i % 9) * 0.1:.1f}s;animation-delay:{(i * 0.17) % 2:.2f}s"/>')
        x += 19.1
    defs = ('<linearGradient id="bg" x1="0" y1="0" x2="1" y2="1"><stop offset="0" stop-color="#0F1014"/><stop offset="1" stop-color="#171A2B"/></linearGradient>'
            '<linearGradient id="tg" x1="0" y1="0" x2="1" y2="0"><stop offset="0" stop-color="#ECEEF4"/><stop offset="1" stop-color="#8EA3FF"/></linearGradient>'
            '<linearGradient id="wg" x1="0" y1="0" x2="1" y2="0"><stop offset="0" stop-color="#5468F0"/><stop offset=".6" stop-color="#9B6BFF"/><stop offset="1" stop-color="#3ED68C"/></linearGradient>'
            '<filter id="blur" x="-50%" y="-50%" width="200%" height="200%"><feGaussianBlur stdDeviation="60"/></filter>')
    style = (".nd{animation:float 6s ease-in-out infinite alternate}@keyframes float{from{transform:translateY(0)}to{transform:translateY(-6px)}}"
             ".wv{transform-box:fill-box;transform-origin:50% 100%;animation-name:wave;animation-timing-function:ease-in-out;animation-iteration-count:infinite;animation-direction:alternate}"
             "@keyframes wave{from{transform:scaleY(.2)}to{transform:scaleY(1)}}"
             ".g1{animation:d1 14s ease-in-out infinite alternate}.g2{animation:d2 17s ease-in-out infinite alternate}"
             "@keyframes d1{to{transform:translate(120px,40px)}}@keyframes d2{to{transform:translate(-140px,-50px)}}"
             ".rise{animation:rise 1.1s cubic-bezier(.2,.8,.2,1) both}@keyframes rise{from{opacity:0;transform:translateY(16px)}to{opacity:1;transform:none}}")
    w("banner.svg", svg(1200, 360, "\n".join(s), defs, style))


# ------------------------------------------------------------------------------------------------ divider
def divider():
    w("divider.svg", svg(1000, 10,
      '<rect x="0" y="4" width="1000" height="2" rx="1" fill="url(#base)"/><rect class="sh" x="-200" y="3" width="200" height="4" rx="2" fill="url(#shine)"/>',
      '<linearGradient id="base" x1="0" x2="1"><stop offset="0" stop-color="#5468F0" stop-opacity="0"/><stop offset=".5" stop-color="#5468F0" stop-opacity=".55"/><stop offset="1" stop-color="#5468F0" stop-opacity="0"/></linearGradient>'
      '<linearGradient id="shine" x1="0" x2="1"><stop offset="0" stop-color="#8EA3FF" stop-opacity="0"/><stop offset=".5" stop-color="#8EA3FF"/><stop offset="1" stop-color="#8EA3FF" stop-opacity="0"/></linearGradient>',
      ".sh{animation:slide 3.6s ease-in-out infinite}@keyframes slide{from{transform:translateX(0)}to{transform:translateX(1200px)}}"))


# ------------------------------------------------------------------------------------------------ typing
def typing():
    lines = ["Draw a system. Hit it with a DDoS. Watch what survives.",
             "Clients that send once, on a timer, at random, or in bursts.",
             "Load balancers, caches, queues, WAFs, CDNs, autoscaling, retries.",
             "Edit the real Python, Node or Bash behind any component.",
             "Export the architecture as PNG, JPG or SVG. Runs offline."]
    cw, dur = 12, 30.0
    clips, texts = [], []
    for i, line in enumerate(lines):
        n = len(line)
        x0 = 66
        t0 = i * 0.2
        span = 0.0933
        step = span / n
        kts, vals = [], []
        if i > 0:
            kts += [0.0]; vals += [0]
        for k in range(n + 1):
            kts.append(t0 + k * step)
            vals.append(k * cw)
        kts.append(t0 + 0.1867)
        vals.append(0)
        # make sure key times are strictly increasing and the first is 0
        if i == 0:
            kts[0] = 0.0
        kt = ";".join(f"{v:.5f}" for v in kts)
        vl = ";".join(str(v) for v in vals)
        clips.append(f'<clipPath id="c{i}"><rect x="{x0}" y="0" width="0" height="56"><animate attributeName="width" calcMode="discrete" dur="{dur}s" repeatCount="indefinite" keyTimes="{kt}" values="{vl}"/></rect></clipPath>')
        texts.append(f'<text x="{x0}" y="35" font-size="20" font-family="\'Courier New\', Courier, monospace" fill="{ACC2}" clip-path="url(#c{i})" textLength="{n * cw}" lengthAdjust="spacingAndGlyphs">{line}</text>')
        # cursor
        cx = ";".join(str(x0 + v) for v in vals[:-1]) + f";{x0}"
        vis = ";".join(["hidden"] + ["visible"] * (len(kts) - 2) + ["hidden"]) if i > 0 else ";".join(["visible"] * (len(kts) - 1) + ["hidden"])
        cxv = ";".join(str(x0 + (v if v else 0)) for v in vals)
        texts.append(f'<rect x="{x0}" y="14" width="3" height="28" rx="1.5" fill="{GRN}" visibility="hidden">'
                     f'<animate attributeName="x" calcMode="discrete" dur="{dur}s" repeatCount="indefinite" keyTimes="{kt}" values="{cxv}"/>'
                     f'<animate attributeName="visibility" calcMode="discrete" dur="{dur}s" repeatCount="indefinite" keyTimes="{kt}" values="{vis}"/></rect>')
    w("typing.svg", svg(900, 56, "\n".join(texts), "".join(clips)))


# ------------------------------------------------------------------------------------------------ stats
def stats():
    items = [("11", "COMPONENT TYPES"), ("9", "THREAT SCENARIOS"), ("4", "REQUEST MODES"), ("5", "BALANCING ALGORITHMS"), ("5", "TEMPLATES"), ("0", "ACCOUNTS NEEDED")]
    s = []
    for i, (n, lab) in enumerate(items):
        x = i * 168
        s.append(f'<g class="t" style="animation-delay:{i * 0.12:.2f}s"><rect x="{x}" y="8" width="152" height="92" rx="16" fill="{CARD}" stroke="{BORDER}"/>'
                 f'<rect x="{x + 14}" y="8" width="124" height="3" rx="1.5" fill="{ACC}"/>' + t(x + 76, 57, n, 36, TXT, 800, "middle")
                 + t(x + 76, 82, lab, 10.5, MUTED, 400, "middle", 'letter-spacing=".8"') + "</g>")
    w("stats.svg", svg(1000, 112, "\n".join(s), "",
      ".t{animation:in .8s cubic-bezier(.2,.8,.2,1) both}@keyframes in{from{opacity:0;transform:translateY(14px)}to{opacity:1;transform:none}}"))


# ------------------------------------------------------------------------------------------------ flow
def flow():
    s = [f'<rect x="10" y="10" width="1080" height="372" rx="22" fill="{BG}" stroke="{ACC}" stroke-width="1.5" stroke-dasharray="7 6" class="march"/>',
         t(550, 38, "ONE NATIVE PROCESS  ·  NO ACCOUNT  ·  NO NETWORK UNLESS YOUR OWN SCRIPTS USE IT", 13, ACC2, 400, "middle", 'letter-spacing="1.6"')]

    def box(x, y, wd, h, title, sub, col):
        return (f'<rect x="{x}" y="{y}" width="{wd}" height="{h}" rx="16" fill="{CARD}" stroke="{BORDER}" stroke-width="1.5"/>'
                f'<rect x="{x + 16}" y="{y}" width="{wd - 32}" height="3" rx="1.5" fill="{col}"/>'
                + t(x + wd / 2, y + h / 2 - 2, title, 17, TXT, 700, "middle") + t(x + wd / 2, y + h / 2 + 20, sub, 12.5, MUTED, 400, "middle"))
    s.append(box(40, 150, 140, 84, "You", "draw · run · attack", ACC2))
    s.append(f'<rect x="300" y="70" width="360" height="236" rx="20" fill="{CARD}" stroke="{ACC}" stroke-width="2"/>')
    s.append(t(480, 104, "Homeorhesis", 19, TXT, 800, "middle") + t(480, 124, "native C++17 application", 12.5, MUTED, 400, "middle"))
    for i, (lab, col) in enumerate([("GPU-drawn UI  (GLFW + wgpu-native)", ACC2), ("Simulation engine + behaviour layer", VIO),
                                    ("Threats · Terminal · Code · Export", GRN)]):
        y = 142 + i * 40
        s.append(f'<rect x="324" y="{y}" width="312" height="32" rx="10" fill="{CARD2}" stroke="{BORDER}"/><circle cx="342" cy="{y + 16}" r="5" fill="{col}"/>' + t(358, y + 21, lab, 13.5))
    s.append(box(800, 62, 270, 86, "Real processes", "python3 · node · bash workers", AMB))
    s.append(box(800, 192, 270, 86, "Image export", "PNG · JPG · SVG", GRN))
    s.append(f'<rect x="340" y="322" width="280" height="48" rx="16" fill="{CARD}" stroke="{BORDER}" stroke-width="1.5"/><rect x="356" y="322" width="248" height="3" rx="1.5" fill="{VIO}"/>'
             + t(480, 352, "Project files  (JSON)", 16, TXT, 700, "middle"))
    P = [("p1", "M180,182 L300,182", ACC, "requests"), ("p2", "M640,106 L800,100", ACC, "start / stop"), ("p3", "M800,130 L640,138", GRN, "stdout / stderr"),
         ("p4", "M640,236 L800,236", ACC, "diagram"), ("p6", "M480,306 L480,322", VIO, ""), ("p7", "M300,206 L180,206", GRN, "metrics · timeline")]
    for pid, d, col, lab in P:
        s.append(f'<path id="{pid}" d="{d}" stroke="{col}" stroke-width="2" fill="none" opacity=".55" stroke-dasharray="4 5"/>')
    s.append(t(240, 170, "clicks, keys", 12, MUTED, 400, "middle") + t(240, 228, "metrics, timeline", 12, MUTED, 400, "middle")
             + t(720, 82, "start / stop", 12, MUTED, 400, "middle") + t(720, 160, "stdout / stderr", 12, MUTED, 400, "middle") + t(720, 226, "diagram", 12, MUTED, 400, "middle"))
    for pid, d, col, lab in P:
        dur = 2.4 + (len(pid) % 3) * 0.5
        for k in range(2):
            b = -(k * dur / 2)
            s.append(f'<circle r="5" fill="{col}"><animateMotion dur="{dur}s" begin="{b:.2f}s" repeatCount="indefinite"><mpath xlink:href="#{pid}"/></animateMotion>'
                     f'<animate attributeName="opacity" values="0;1;1;0" dur="{dur}s" begin="{b:.2f}s" repeatCount="indefinite"/></circle>')
    w("flow.svg", svg(1100, 392, "\n".join(s), "", ".march{animation:march 3s linear infinite}@keyframes march{to{stroke-dashoffset:-26}}"))


# ------------------------------------------------------------------------------------------------ features
def features():
    cards = [("Build", "Drag, connect, group", ACC, 'M-16,10 L0,-14 L16,10 Z M-16,10 L16,10'),
             ("Simulate", "Virtual-clock engine", GRN, 'M-12,-14 L14,0 L-12,14 Z'),
             ("Attack", "DDoS, MITM, chaos", RED, 'M0,-16 L14,-6 L10,14 L-10,14 L-14,-6 Z'),
             ("Script", "Real Python / Node / Bash", AMB, 'M-8,-12 L-18,0 L-8,12 M8,-12 L18,0 L8,12'),
             ("Export", "PNG, JPG, SVG", CYAN, 'M-16,-12 H16 V12 H-16 Z M-16,6 L-6,-4 L2,4 L8,-2 L16,6')]
    s = []
    for i, (title, sub, col, path) in enumerate(cards):
        x = 30 + i * 190
        s.append(f'<g class="c" style="animation-delay:{i * 0.4:.1f}s"><rect x="{x}" y="14" width="176" height="206" rx="20" fill="{CARD}" stroke="{BORDER}" stroke-width="1.5"/>'
                 f'<rect class="top" x="{x + 18}" y="14" width="140" height="3.5" rx="1.75" fill="{col}" style="animation-delay:{i * 0.4:.1f}s"/>'
                 f'<g transform="translate({x + 88},104)"><path d="{path}" fill="none" stroke="{col}" stroke-width="3" stroke-linejoin="round" stroke-linecap="round"/></g>'
                 + t(x + 88, 168, title, 21, TXT, 700, "middle") + t(x + 88, 194, sub, 13.5, MUTED, 400, "middle") + "</g>")
    w("features.svg", svg(1000, 250, "\n".join(s), "",
      ".c{animation:bob 4.5s ease-in-out infinite alternate}@keyframes bob{to{transform:translateY(-6px)}}.top{animation:glow 4.5s ease-in-out infinite alternate}@keyframes glow{from{opacity:.35}to{opacity:1}}"))


# ------------------------------------------------------------------------------------------------ threat matrix
def matrix():
    cols = ["Firewall / WAF", "CDN", "Rate limit", "Autoscale", "TLS link", "Retries", "Circuit breaker", "Load balancer"]
    rows = [("DDoS flood", [2, 2, 2, 2, 0, 0, 0, 1]), ("Slowloris", [2, 2, 2, 2, 0, 0, 0, 1]), ("SQL injection", [2, 2, 0, 0, 0, 0, 0, 0]),
            ("Brute force", [2, 2, 2, 0, 0, 0, 0, 0]), ("Man-in-the-middle", [0, 0, 0, 0, 2, 0, 0, 0]),
            ("Network partition", [0, 0, 0, 0, 0, 2, 2, 2]), ("Chaos / zone outage", [0, 0, 0, 1, 0, 2, 2, 2])]
    x0, y0, cw, rh = 230, 118, 92, 34
    s = [f'<rect width="1000" height="{y0 + len(rows) * rh + 70}" rx="22" fill="{BG}" stroke="{BORDER}" stroke-width="1.5"/>',
         t(500, 38, "What helps against what", 19, TXT, 700, "middle"),
         t(500, 60, "How the simulator models each defence. Filled = strong mitigation, ring = partial.", 13, MUTED, 400, "middle")]
    for j, c in enumerate(cols):
        cx = x0 + j * cw + cw / 2
        s.append(t(cx, 100, c, 11.5, ACC2, 600, "middle"))
    for i, (name, vals) in enumerate(rows):
        y = y0 + i * rh
        if i % 2 == 0:
            s.append(f'<rect x="20" y="{y}" width="960" height="{rh}" rx="10" fill="{CARD}"/>')
        s.append(t(40, y + 22, name, 14.5, TXT, 600))
        for j, v in enumerate(vals):
            cx, cy = x0 + j * cw + cw / 2, y + rh / 2
            if v == 2:
                s.append(f'<circle class="dot" cx="{cx}" cy="{cy}" r="7.5" fill="{GRN}" style="animation-delay:{(i + j) * 0.15:.2f}s"/>')
            elif v == 1:
                s.append(f'<circle cx="{cx}" cy="{cy}" r="6.5" fill="none" stroke="{GRN}" stroke-width="2"/>')
            else:
                s.append(f'<circle cx="{cx}" cy="{cy}" r="2.5" fill="{FAINT}" opacity=".6"/>')
    s.append(t(500, y0 + len(rows) * rh + 44, "Combine them: the Secure edge template stacks CDN + WAF + load balancing in front of the origin.", 12.5, FAINT, 400, "middle"))
    w("threats.svg", svg(1000, y0 + len(rows) * rh + 70, "\n".join(s), "", ".dot{animation:pulse 2.4s ease-in-out infinite alternate}@keyframes pulse{from{opacity:.65}to{opacity:1}}"))


for f in (banner, divider, typing, stats, flow, features, matrix):
    f()
print("assets written to", os.path.abspath(OUT))
