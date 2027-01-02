#!/usr/bin/env python3
"""Unified MEGA UtilityComplex map renderer (cad / rooms / macro).

Usage:
  python3 tools/render_worldgen_maps.py --input plan.json --out-dir docs/previews --mode all

Input JSON schema (produced by a tiny dumper against UtilityMacroPlan):
  { "seed": 1, "starter": {x0,z0,x1,z1,doorX,doorZ,arteryX,spawnX,spawnZ},
    "corridors": [[x0,z0,x1,z1,isLoop], ...],
    "rooms": [{x0,z0,x1,z1,type,pillar,ops:[[ox0,oz0,ox1,oz1,hasDoor,isGlass],...]}, ...],
    "gates": [[gx,gz,kind(0=clear,1=gas,2=stalker),hasBoiler,bx,bz,idx], ...],
    "pipes": [[x0,z0,x1,z1,kind(0=guide,1=hazard,2=steam)], ...] }
"""
import argparse
import json
import os
import subprocess
from PIL import Image


def render_cad_pixel(data, out_dir, span=132, scale=4, pad=16):
    x_min, x_max = -span, span
    z_min, z_max = -span, span
    w, h = x_max - x_min + 1, z_max - z_min + 1
    walk = [[0] * w for _ in range(h)]

    def fill(x0, z0, x1, z1, val=1):
        for z in range(max(z_min, z0), min(z_max, z1) + 1):
            row = walk[z - z_min]
            for x in range(max(x_min, x0), min(x_max, x1) + 1):
                row[x - x_min] = val

    for x0, z0, x1, z1, _ in data.get("corridors", []):
        fill(x0, z0, x1, z1, 1)
    for r in data.get("rooms", []):
        fill(r["x0"], r["z0"], r["x1"], r["z1"], 1)
        if r.get("pillar"):
            px, pz = (r["x0"] + r["x1"]) // 2, (r["z0"] + r["z1"]) // 2
            fill(px - 1, pz - 1, px + 1, pz + 1, 0)
        for ox0, oz0, ox1, oz1, _, is_glass in r.get("ops", []):
            if not is_glass:
                fill(ox0, oz0, ox1, oz1, 1)
    sr = data.get("starter")
    if sr:
        fill(sr["x0"], sr["z0"], sr["x1"], sr["z1"], 1)
        if "doorX" in sr and "arteryX" in sr:
            fill(sr["doorX"], sr["doorZ"], sr["arteryX"], sr["doorZ"], 1)

    def is_walk(x, z):
        if x < x_min or x > x_max or z < z_min or z > z_max:
            return 0
        return walk[z - z_min][x - x_min]

    iw, ih = w * scale + pad * 2, h * scale + pad * 2
    img = Image.new("1", (iw, ih), 1)
    px = img.load()
    for z in range(z_min, z_max + 2):
        py = pad + (z - z_min) * scale
        for x in range(x_min, x_max + 1):
            if is_walk(x, z - 1) != is_walk(x, z):
                x0 = pad + (x - x_min) * scale
                for dx in range(scale + 1):
                    px[x0 + dx, py] = 0
    for x in range(x_min, x_max + 2):
        px_x = pad + (x - x_min) * scale
        for z in range(z_min, z_max + 1):
            if is_walk(x - 1, z) != is_walk(x, z):
                z0 = pad + (z - z_min) * scale
                for dz in range(scale + 1):
                    px[px_x, z0 + dz] = 0

    seed = data.get("seed", 1)
    out_png = os.path.join(out_dir, f"seed{seed}_cad_pixel.png")
    img.save(out_png)
    print(f"Saved {out_png} ({iw}x{ih}, 1-bit unaliased)")


def svg_to_png(svg_path, png_path):
    subprocess.run(["rsvg-convert", "-o", png_path, svg_path], check=True)
    print(f"Saved {png_path}")


def render_rooms_map(data, out_dir, span=256, scale=3.1):
    x_min, x_max = -span, span
    z_min, z_max = -span, span
    pad_l, pad_t, pad_b, legend_w = 60, 72, 48, 320
    map_w, map_h = int((x_max - x_min) * scale), int((z_max - z_min) * scale)
    w, h = pad_l + map_w + legend_w, pad_t + map_h + pad_b
    tx = lambda x: pad_l + (x - x_min) * scale
    ty = lambda z: pad_t + (z - z_min) * scale

    seed = data.get("seed", 1)
    svg = [
        f'<svg xmlns="http://www.w3.org/2000/svg" width="{w}" height="{h}" viewBox="0 0 {w} {h}">',
        '<defs><style>text { font-family: "DejaVu Sans", Arial, sans-serif; }</style></defs>',
        f'<rect x="0" y="0" width="{w}" height="{h}" fill="#080d19"/>',
        f'<rect x="{pad_l}" y="{pad_t}" width="{map_w}" height="{map_h}" fill="#0d1526" stroke="#334155" stroke-width="2"/>',
        f'<text x="{pad_l}" y="38" fill="#f8fafc" font-size="25" font-weight="bold">MEGA — Room Plan {span*2}x{span*2}m (seed={seed})</text>',
    ]
    for v in range(x_min, x_max + 1, 128):
        px, py = tx(v), ty(v)
        svg.append(f'<line x1="{px:.1f}" y1="{pad_t}" x2="{px:.1f}" y2="{pad_t+map_h}" stroke="#1e293b" stroke-width="1.2" stroke-dasharray="6,4"/>')
        svg.append(f'<line x1="{pad_l}" y1="{py:.1f}" x2="{pad_l+map_w}" y2="{py:.1f}" stroke="#1e293b" stroke-width="1.2" stroke-dasharray="6,4"/>')
    for x0, z0, x1, z1, is_loop in data.get("corridors", []):
        if x1 < x_min or x0 > x_max or z1 < z_min or z0 > z_max:
            continue
        svg.append(f'<rect x="{tx(max(x_min,x0)):.1f}" y="{ty(max(z_min,z0)):.1f}" width="{(min(x_max,x1)-max(x_min,x0)+1)*scale:.1f}" height="{(min(z_max,z1)-max(z_min,z0)+1)*scale:.1f}" fill="{"#1e293b" if is_loop else "#334155"}" stroke="#475569" stroke-width="0.8"/>')

    colors = {
        "BoilerHall": ("#7c2d12", "#f97316", "BH"),
        "RackWarehouse": ("#1e3a5f", "#38bdf8", "RW"),
        "ControlRoom": ("#134e4a", "#2dd4bf", "CR"),
        "BreakRoom": ("#312e81", "#818cf8", "BR"),
        "Workshop": ("#3f3f46", "#a1a1aa", "WS"),
        "TransformerRoom": ("#4c1d95", "#c084fc", "TR"),
    }
    counts = {}
    for r in data.get("rooms", []):
        if r["x1"] < x_min or r["x0"] > x_max or r["z1"] < z_min or r["z0"] > z_max:
            continue
        t = r.get("type", "Room")
        counts[t] = counts.get(t, 0) + 1
        fill, stroke, short = colors.get(t, ("#334155", "#94a3b8", "RM"))
        rw, rh = (r["x1"] - r["x0"] + 1) * scale, (r["z1"] - r["z0"] + 1) * scale
        svg.append(f'<rect x="{tx(r["x0"]):.1f}" y="{ty(r["z0"]):.1f}" width="{rw:.1f}" height="{rh:.1f}" fill="{fill}" stroke="{stroke}" stroke-width="1.4"/>')
        if r.get("pillar"):
            px, py = tx((r["x0"] + r["x1"]) // 2 - 1), ty((r["z0"] + r["z1"]) // 2 - 1)
            svg.append(f'<rect x="{px:.1f}" y="{py:.1f}" width="{3*scale:.1f}" height="{3*scale:.1f}" fill="#0d1526" stroke="{stroke}" stroke-width="0.9"/>')
        for ox0, oz0, ox1, oz1, has_door, is_glass in r.get("ops", []):
            oc = "#22d3ee" if is_glass else ("#fbbf24" if has_door else "#e2e8f0")
            svg.append(f'<rect x="{tx(ox0):.1f}" y="{ty(oz0):.1f}" width="{(ox1-ox0+1)*scale:.1f}" height="{(oz1-oz0+1)*scale:.1f}" fill="{oc}"/>')
        if rw >= 14 and rh >= 14:
            svg.append(f'<text x="{tx(r["x0"])+rw/2:.1f}" y="{ty(r["z0"])+rh/2+3:.1f}" fill="#f8fafc" font-size="8" font-weight="bold" text-anchor="middle">{short}</text>')
    svg.append('</svg>')
    svg_path = os.path.join(out_dir, f"seed{seed}_rooms_map.svg")
    with open(svg_path, "w") as f:
        f.write("\n".join(svg))
    svg_to_png(svg_path, os.path.join(out_dir, f"seed{seed}_rooms_map.png"))


def render_macro_map(data, out_dir, span=1024, scale=0.85):
    x_min, x_max = -span, span
    z_min, z_max = -span, span
    pad_l, pad_t, pad_b, legend_w = 64, 72, 48, 300
    map_w, map_h = int((x_max - x_min) * scale), int((z_max - z_min) * scale)
    w, h = pad_l + map_w + legend_w, pad_t + map_h + pad_b
    tx = lambda x: pad_l + (x - x_min) * scale
    ty = lambda z: pad_t + (z - z_min) * scale

    seed = data.get("seed", 1)
    svg = [
        f'<svg xmlns="http://www.w3.org/2000/svg" width="{w}" height="{h}" viewBox="0 0 {w} {h}">',
        '<defs><style>text { font-family: "DejaVu Sans", Arial, sans-serif; }</style></defs>',
        f'<rect x="0" y="0" width="{w}" height="{h}" fill="#080d19"/>',
        f'<rect x="{pad_l}" y="{pad_t}" width="{map_w}" height="{map_h}" fill="#0d1526" stroke="#334155" stroke-width="2"/>',
        f'<text x="{pad_l}" y="38" fill="#f8fafc" font-size="25" font-weight="bold">MEGA — Macro Map {span*2}x{span*2}m (seed={seed})</text>',
    ]
    for x0, z0, x1, z1, is_loop in data.get("corridors", []):
        if x1 < x_min or x0 > x_max or z1 < z_min or z0 > z_max:
            continue
        svg.append(f'<rect x="{tx(max(x_min,x0)):.1f}" y="{ty(max(z_min,z0)):.1f}" width="{max(2.0,(min(x_max,x1)-max(x_min,x0)+1)*scale):.1f}" height="{max(2.0,(min(z_max,z1)-max(z_min,z0)+1)*scale):.1f}" fill="{"#1e293b" if is_loop else "#334155"}"/>')
    for x0, z0, x1, z1, is_boiler in data.get("rooms", []):
        if isinstance(x0, dict):
            continue
        if x1 < x_min or x0 > x_max or z1 < z_min or z0 > z_max:
            continue
        col = "#c2410c" if is_boiler else "#1e3a5f"
        svg.append(f'<rect x="{tx(x0):.1f}" y="{ty(z0):.1f}" width="{max(2.2,(x1-x0+1)*scale):.1f}" height="{max(2.2,(z1-z0+1)*scale):.1f}" fill="{col}"/>')
    for x0, z0, x1, z1, kind in data.get("pipes", []):
        if x1 < x_min or x0 > x_max or z1 < z_min or z0 > z_max:
            continue
        col, sw = ("#22d3ee", 1.5) if kind == 2 else (("#fbbf24", 2.4) if kind == 0 else ("#ef4444", 3.5))
        svg.append(f'<line x1="{tx(x0+0.5):.1f}" y1="{ty(z0+0.5):.1f}" x2="{tx(x1+0.5):.1f}" y2="{ty(z1+0.5):.1f}" stroke="{col}" stroke-width="{sw}"/>')
    for gx, gz, k, has_b, bx, bz, _ in data.get("gates", []):
        px, py = tx(gx + 0.5), ty(gz + 0.5)
        if k == 1:
            if has_b:
                svg.append(f'<line x1="{px:.1f}" y1="{py:.1f}" x2="{tx(bx):.1f}" y2="{ty(bz):.1f}" stroke="#fde047" stroke-width="1.0" stroke-dasharray="2,3" opacity="0.55"/>')
            svg.append(f'<circle cx="{px:.1f}" cy="{py:.1f}" r="5.5" fill="#dc2626" stroke="#fef08a" stroke-width="1.2"/>')
        elif k == 2:
            svg.append(f'<polygon points="{px:.1f},{py-5:.1f} {px+5:.1f},{py:.1f} {px:.1f},{py+5:.1f} {px-5:.1f},{py:.1f}" fill="#a855f7"/>')
    svg.append('</svg>')
    svg_path = os.path.join(out_dir, f"seed{seed}_macro_map.svg")
    with open(svg_path, "w") as f:
        f.write("\n".join(svg))
    svg_to_png(svg_path, os.path.join(out_dir, f"seed{seed}_macro_map.png"))


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--input", required=True)
    p.add_argument("--out-dir", required=True)
    p.add_argument("--mode", choices=["cad", "rooms", "macro", "all"], default="all")
    args = p.parse_args()
    os.makedirs(args.out_dir, exist_ok=True)
    with open(args.input) as f:
        data = json.load(f)
    if args.mode in ("cad", "all"):
        render_cad_pixel(data, args.out_dir)
    if args.mode in ("rooms", "all") and data.get("rooms") and isinstance(data["rooms"][0], dict):
        render_rooms_map(data, args.out_dir)
    if args.mode in ("macro", "all") and "gates" in data:
        render_macro_map(data, args.out_dir)


if __name__ == "__main__":
    main()
