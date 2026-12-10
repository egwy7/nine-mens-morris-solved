"""Draws the README charts as plain SVG. Input: docs/moving_tables.csv (from tools/tablestats)."""

import csv
import math
from html import escape
from pathlib import Path

HERE = Path(__file__).parent
SURFACE = "#eef0ec"
INK = "#1f2826"
MUTED = "#5b6664"
GRID = "#c9cfc6"
RAMP = ["#74b6a7", "#4c9b8b", "#2a7f70", "#136356", "#0a463d"]
WIN, DRAW, LOSS = "#008c74", "#a3a8a2", "#c47a1a"
FONT = "Segoe UI, Helvetica, Arial, sans-serif"


def text(x, y, s, size=13, fill=INK, anchor="start", weight=400):
    return (f'<text x="{x}" y="{y}" font-size="{size}" fill="{fill}" text-anchor="{anchor}" '
            f'font-weight="{weight}">{escape(str(s))}</text>')


def svg(width, height, body):
    return (f'<svg xmlns="http://www.w3.org/2000/svg" width="{width}" height="{height}" '
            f'viewBox="0 0 {width} {height}" font-family="{FONT}">'
            f'<rect width="{width}" height="{height}" rx="8" fill="{SURFACE}"/>{body}</svg>\n')


def load():
    rows = {}
    with open(HERE / "moving_tables.csv") as f:
        for r in csv.DictReader(f):
            rows[(int(r["us"]), int(r["them"]))] = {k: int(v) for k, v in r.items()}
    return rows


def heatmap(rows, value, x0, y0, title, fmt, bins, empty=lambda r: False):
    cell, gap = 44, 2
    out = [text(x0, y0 - 52, title, 15, weight=600)]
    out.append(text(x0 + 3.5 * (cell + gap), y0 - 24, "opponent's pieces", 12, MUTED, "middle"))
    for j, nt in enumerate(range(3, 10)):
        out.append(text(x0 + j * (cell + gap) + cell / 2, y0 - 2, nt, 12, MUTED, "middle"))
    for i, nu in enumerate(range(3, 10)):
        y = y0 + 6 + i * (cell + gap)
        out.append(text(x0 - 10, y + cell / 2 + 4, nu, 12, MUTED, "end"))
        for j, nt in enumerate(range(3, 10)):
            r = rows[(nu, nt)]
            v = value(r)
            x = x0 + j * (cell + gap)
            if empty(r):
                out.append(f'<rect x="{x}" y="{y}" width="{cell}" height="{cell}" rx="3" fill="{GRID}">'
                           f'<title>{nu} vs {nt}: no wins</title></rect>')
                out.append(text(x + cell / 2, y + cell / 2 + 4, "–", 11.5, MUTED, "middle"))
                continue
            step = next(k for k, edge in enumerate(bins[1:]) if v <= edge)
            out.append(f'<rect x="{x}" y="{y}" width="{cell}" height="{cell}" rx="3" fill="{RAMP[step]}">'
                       f'<title>{nu} vs {nt}: {escape(fmt(v))}</title></rect>')
            out.append(text(x + cell / 2, y + cell / 2 + 4, fmt(v), 11.5,
                            "#ffffff" if step >= 2 else INK, "middle"))
    label_y = y0 + 6 + 7 * (cell + gap) / 2 + 4
    out.append(f'<text transform="translate({x0 - 34},{label_y}) rotate(-90)" font-size="12" '
               f'fill="{MUTED}" text-anchor="middle">pieces of the side to move</text>')
    # legend
    ly = y0 + 6 + 7 * (cell + gap) + 14
    for k, color in enumerate(RAMP):
        out.append(f'<rect x="{x0 + k * 46}" y="{ly}" width="44" height="10" rx="2" fill="{color}"/>')
        out.append(text(x0 + k * 46, ly + 24, fmt(bins[k]), 10.5, MUTED))
    out.append(text(x0 + 5 * 46 + 6, ly + 9, fmt(bins[5]), 10.5, MUTED))
    return out


def win_map(rows):
    share = lambda r: 100 * r["wins"] / r["positions"]
    longest = lambda r: math.ceil(r["longest_win"] / 2)
    body = []
    pct = lambda v: "<1%" if 0 < v < 0.5 else f"{v:.0f}%"
    body += heatmap(rows, share, 70, 84, "Positions the side to move wins", pct,
                    [0, 20, 40, 60, 80, 100], empty=lambda r: r["wins"] == 0)
    body += heatmap(rows, longest, 470, 84, "Longest forced win, in moves", lambda v: f"{v:.0f}",
                    [0, 20, 40, 60, 80, 110], empty=lambda r: r["wins"] == 0)
    body.append(text(30, 482, "Moving phase only, symmetric copies counted once. "
                     "A move here is one turn by the winning side; – means no wins at all.", 11.5, MUTED))
    return svg(840, 500, "".join(body))


def outcomes():
    # share of all table slots, from tools/analyze over the full solve
    data = [("Moving phase", 47.9, 20.7, 31.4), ("Placement phase", 55.2, 23.3, 21.5)]
    body = [text(30, 36, "Outcome for the side to move, across all solved positions", 15, weight=600)]
    x0, width, bar = 170, 600, 30
    legend = [("wins", WIN), ("draw", DRAW), ("loses", LOSS)]
    for k, (name, color) in enumerate(legend):
        lx = x0 + k * 90
        body.append(f'<rect x="{lx}" y="52" width="12" height="12" rx="2" fill="{color}"/>')
        body.append(text(lx + 18, 62, name, 12, MUTED))
    for i, (name, win, draw, loss) in enumerate(data):
        y = 90 + i * 58
        body.append(text(x0 - 14, y + bar / 2 + 5, name, 13, INK, "end"))
        x = x0
        for share, color in ((win, WIN), (draw, DRAW), (loss, LOSS)):
            w = width * share / 100
            body.append(f'<rect x="{x}" y="{y}" width="{w - 2}" height="{bar}" rx="3" fill="{color}">'
                        f'<title>{name}: {share}%</title></rect>')
            body.append(text(x + 8, y + bar / 2 + 5, f"{share}%", 12.5,
                             "#ffffff" if color == WIN else INK))
            x += w
    return svg(800, 200, "".join(body))


if __name__ == "__main__":
    (HERE / "win-map.svg").write_text(win_map(load()), encoding="utf-8")
    (HERE / "outcomes.svg").write_text(outcomes(), encoding="utf-8")
    print("wrote win-map.svg, outcomes.svg")
