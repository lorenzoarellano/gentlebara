# /// script
# dependencies = ["pillow", "numpy", "resvg-py", "scipy"]
# ///
"""Convierte arte/ en placa/src/arte.bin y arte.h.   Uso: uv run herramientas/hacer_arte.py"""
import io, math, re
from pathlib import Path
import numpy as np, resvg_py
from PIL import Image, ImageDraw, ImageFont
from scipy import ndimage as nd

R = Path(__file__).resolve().parent.parent
ARTE, SAL = R / "arte", R / "placa/src"
W, H = 244, 238
ACENTO, CREMA, FONDO_BTN, TINTA = "#F095C8", "#F6EFF3", "#2A1523", "#1A0D15"
blob, cab = bytearray(), []


def agrega(datos: bytes) -> int:
    while len(blob) % 4: blob.append(0)
    p = len(blob); blob.extend(datos); return p


def svg(s, w, h, escala=1):
    b = bytes(resvg_py.svg_to_bytes(svg_string=s, width=w * escala, height=h * escala))
    return Image.open(io.BytesIO(b)).convert("RGBA")


def reduce(im, w, h):
    """Reduce con alfa premultiplicado, para que no salgan orillas grises."""
    a = np.asarray(im).astype(np.float32); al = a[..., 3] / 255
    ch = [Image.fromarray(a[..., 0] / 255 * al).resize((w, h), Image.LANCZOS), Image.fromarray(al).resize((w, h), Image.LANCZOS)]
    lp, al = (np.clip(np.asarray(c), 0, 1) for c in ch)
    return np.where(al > .003, lp / np.maximum(al, .003), 0).clip(0, 1), al


def rle(lum, al):
    """0 = transparente, 1..15 = gris opaco, 16..31 = blanco con alfa. Pares (valor, largo) por renglón."""
    v = np.where(al >= .97, 1 + np.round(lum * 14), np.where(al * lum < .05, 0, 16 + np.round(al * lum * 15))).astype(np.uint8)
    out = bytearray()
    for fila in v:
        cortes = np.flatnonzero(np.diff(fila)) + 1
        ini = np.concatenate([[0], cortes]); fin = np.concatenate([cortes, [len(fila)]])
        for a, b in zip(ini, fin):
            n = int(b - a)
            while n > 0: out += bytes([fila[a], min(n, 255)]); n -= 255
    return bytes(out)


def silueta(im, radio=18, p=60):
    """Rellena de negro el interior del trazo blanco, cerrando huecos pequeños del contorno."""
    g = np.asarray(im)[..., 3] / 255; m = np.pad(g > .4, ((p, p), (p, p)))
    col = np.flatnonzero(m[-p - 4]); m[-p:, col.min():col.max()] = True      # la base cierra la figura
    c = nd.binary_fill_holes(nd.distance_transform_edt(~m) <= radio)
    s = (nd.distance_transform_edt(c) > radio + 2)[p:-p, p:-p]
    l = np.where(s, g, 1) * 255; a = np.where(s, 1, g) * 255
    return Image.fromarray(np.stack([l, l, l, a], -1).astype(np.uint8), "RGBA")


# ---- capibara: logo bailando + tiras del video
t = (ARTE / "logo.svg").read_text()
trazos = re.findall(r'<path class="st0" d="([^"]+)"/>', t)[:3]
NB = 13
cuadros = []
for i in range(NB):
    k = -math.cos(math.pi * i / (NB - 1))          # de -1 a 1, suave
    sy = .9825 + .0175 * k; g = 1.4 * k
    cx, by = 143.9 + 127.25, 595.5
    g_ = f'<g transform="translate({cx} {by}) scale(1 {sy}) rotate({g}) translate({-cx} {-by})">'
    s = (f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="143.9 347.8 254.5 247.7" preserveAspectRatio="none">{g_}'
         f'<svg x="143.9" y="347.8" width="254.5" height="247.7" viewBox="143.9 347.8 254.5 247.7"><g fill="#fff">'
         + "".join(f'<path d="{p}"/>' for p in trazos) + '</g></svg></g></svg>')
    cuadros.append(rle(*reduce(silueta(svg(s, W, H, 3)), W, H)))
grupos = {"BAILA": NB}
for nombre, n in (("escucha", 26), ("compone", 25), ("duerme", 22)):
    im = Image.open(ARTE / f"{nombre}.png").convert("RGBA"); cw = im.width // 8; ch = im.height // math.ceil(n / 8)
    for i in range(n):
        x, y = i % 8 * cw, i // 8 * ch
        lum, al = reduce(im.crop((x, y, x + cw, y + ch)), W, H)
        al[:3] = 0
        cuadros.append(rle(np.clip(lum * 255 / 244, 0, 1), al))
    grupos[nombre.upper()] = n
pos = [agrega(c) for c in cuadros]
print("cuadros", len(cuadros), "KB", sum(map(len, cuadros)) // 1024)
cab.append(f"constexpr int CAPI_W={W}, CAPI_H={H};")
b = 0
for k, n in grupos.items(): cab.append(f"constexpr int C_{k}={b}, N_{k}={n};"); b += n
cab.append("static const uint32_t CAPI_POS[]={" + ",".join(map(str, pos)) + "};")

# ---- La manada: tiras en color. 32.. = color (rosa, ámbar, menta) * 8 + intensidad
def rle_color(im):
    a = np.asarray(im).astype(float); c, al = a[..., :3], a[..., 3] / 255; mx, mn = c.max(-1), c.min(-1)
    v = np.where(al >= .97, 1 + np.round(mn / 255 * 14), np.where(al * mx / 255 < .05, 0, 16 + np.round(al * mx / 255 * 15))).astype(np.uint8)
    pal = np.array([[240, 149, 200], [242, 184, 109], [180, 231, 199]], float); sat = (mx - mn > 38) & (al > .2)
    ci = np.argmin([np.abs(c / np.maximum(mx, 1)[..., None] - p / p.max()).sum(-1) for p in pal], 0)
    v = np.where(sat, 32 + ci * 8 + np.round(np.clip(al * mx / 242, 0, 1) * 7), v).astype(np.uint8); out = bytearray()
    for f in v:
        k = np.concatenate([[0], np.flatnonzero(np.diff(f)) + 1, [len(f)]])
        for x, y in zip(k[:-1], k[1:]):
            n = int(y - x)
            while n > 0: out += bytes([f[x], min(n, 255)]); n -= 255
    return bytes(out)


cab.append("struct Tira{uint8_t w,h; int16_t ax,ay; const uint32_t*pos;};"); antes = len(blob)
TIRAS = [("lista", "lista", 158, 5.7, None), ("duerme", "duerme", 158, 5.7, None), ("cria_lista", "cria_lista", 84, 11, None), ("cria_sigue", "cria_sigue", 84, 11, [2]),
         ("cria_trabaja", "cria_trabaja", 84, -10, None), ("cria_duerme", "cria_duerme", 84, -10, None)]
POSES = ("lista", "trabaja", "te_necesita", "termino", "fallo", "duerme")            # mismo orden que ESTADOS en agentes.h
TIRAS += [("g_" + p, p, 144, 0, None) for p in POSES] + [("m_" + p, p, 104, 0, range(0, 12, 2)) for p in POSES]
TIRAS += [("c_" + p, "cria_" + p, 84, 0, range(0, 12, 2)) for p in ("lista", "trabaja", "termino", "fallo")]
TIRAS += [("r_" + p, p, 200, 0, None) for p in ("lista", "te_escucha", "habla")]
TIRAS += [("i_" + p, p, 144, 18.2, None) for p in ("lista", "trabaja", "te_necesita", "termino", "duerme")]     # portada: inclinada sobre el planeta chico
for sale, nombre, ancho, giro, solo in TIRAS:
    im = Image.open(ARTE / f"manada/{nombre}.png"); E = ancho / 250; cs = []; PX, PY = (110, 60) if giro > 12 else (30, 10); AW, AH = 250 + 2 * PX, 300 + PY
    for i in solo or range(12):
        c = Image.new("RGBA", (AW, AH)); c.paste(im.crop((i * 250, 0, i * 250 + 250, 270)), (PX, PY))
        cs.append(c.rotate(giro, Image.BICUBIC, center=(PX + 105, PY + 270)).resize((round(AW * E), round(AH * E)), Image.LANCZOS))
    x0, y0, x1, y1 = np.array([c.getchannel("A").point(lambda v: 255 * (v > 12)).getbbox() for c in cs]).T
    x0, y0, x1, y1 = int(x0.min()), int(y0.min()), int(x1.max()), int(y1.max()); n = "T_" + sale.upper()
    cab.append(f"static const uint32_t {n}_P[]={{{','.join(str(agrega(rle_color(c.crop((x0, y0, x1, y1))))) for c in cs)}}};\nstatic const Tira {n}{{{x1 - x0},{y1 - y0},{round((PX + 105) * E) - x0},{round((PY + 270) * E) - y0},{n}_P}};")
print("manada", (len(blob) - antes) // 1024, "KB")

# ---- adornos: por pixel (cobertura, relleno)
cab.append("struct Masc{uint32_t pos; uint8_t w,h;};")


def masc(nombre, im):
    a = np.asarray(im); d = np.stack([a[..., 3], (a[..., 0].astype(int) * a[..., 3] // 255).astype(np.uint8)], -1)
    cab.append(f"constexpr Masc {nombre}{{{agrega(d.tobytes())},{im.width},{im.height}}};")


dos = "M10 4 28 1v21.5a6 5 0 1 1-3-4.3V8.5L13 10.5v15a6 5 0 1 1-3-4.3Z"
uno = "M14 5v19.5a7 5.5 0 1 1-3.5-4.8V2h3.5c1 5 8 6 7 14-2-4-4-5-7-6Z"
X = 'xmlns="http://www.w3.org/2000/svg"'
for n, d in (("NOTA2", dos), ("NOTA1", uno)):
    masc(n, svg(f'<svg {X} viewBox="-2 -2 34 38"><path d="{d}" fill="none" stroke="#000" stroke-width="4" stroke-linejoin="round"/><path d="{d}" fill="#fff"/></svg>', 36, 40))
masc("CHISPA", svg(f'<svg {X} viewBox="-1 -1 26 26"><path d="M12 0c1.5 8 4 10.5 12 12-8 1.5-10.5 4-12 12-1.5-8-4-10.5-12-12C8 10.5 10.5 8 12 0Z" fill="#fff"/></svg>', 34, 34))
for i, d in enumerate(("M16 28a22 22 0 0 0 0 28", "M38 18a38 38 0 0 0 0 48", "M61 8a54 54 0 0 0 0 68")):
    masc(f"ONDA{i}", svg(f'<svg {X} viewBox="0 0 84 84"><path d="{d}" fill="none" stroke="#fff" stroke-width="7" stroke-linecap="round"/></svg>', 84, 84))


def fuente(tam, peso):
    f = ImageFont.truetype(str(ARTE / "fuentes/Figtree.ttf"), tam); f.set_variation_by_axes([peso]); return f


z = Image.new("RGBA", (40, 40), (0, 0, 0, 0)); d = ImageDraw.Draw(z)
d.text((20, 20), "z", font=fuente(42, 700), anchor="mm", fill="#fff", stroke_width=3, stroke_fill="#000")
masc("ZETA", z)


# ---- iconos de la cortina: blancos, se tiñen al dibujar
_L = 'fill="none" stroke="#fff" stroke-width="2.1" stroke-linecap="round" stroke-linejoin="round"'
_ALTA = '<path fill="#fff" d="M3.500 9.500v5h3.300l5 4V5.500l-5 4Z"/>'
for n, d in (("I_ALTA", _ALTA + f'<path {_L} d="M15.500 9a4.200 4.200 0 0 1 0 6M18.300 6.300a8 8 0 0 1 0 11.400"/>'),
             ("I_MUDO", _ALTA + f'<path {_L} d="M16 9.500l5 5M21 9.500l-5 5"/>'),
             ("I_SOL", '<circle cx="12" cy="12" r="4.300" fill="#fff"/>' + f'<path {_L} d="M12 2.500v2M12 19.500v2M2.500 12h2M19.500 12h2M5.300 5.300l1.400 1.400M17.300 17.300l1.400 1.400M5.300 18.700l1.400-1.400M17.300 6.700l1.400-1.400"/>'),
             ("I_WIFI", f'<path {_L} d="M2.500 9.300a14 14 0 0 1 19 0M5.800 12.900a9 9 0 0 1 12.400 0M9 16.300a4.300 4.300 0 0 1 6 0"/><circle cx="12" cy="19.300" r="1.500" fill="#fff"/>'),
             ("I_CAMPANA", f'<path {_L} d="M6 16.500V11a6 6 0 0 1 12 0v5.500l1.500 1.500h-15ZM10 21h4"/>'),
             ("I_CALLA", f'<path {_L} d="M8 6.500A6 6 0 0 1 18 11v4M6 10.500v6L4.500 18H16M10 21h4M3.500 3.500l17 17"/>'),
             ("I_VOZ", f'<path {_L} d="M6.500 4h11A3.500 3.500 0 0 1 21 7.500v6a3.500 3.500 0 0 1-3.500 3.500H12l-4.500 4V17h-1A3.500 3.500 0 0 1 3 13.500v-6A3.500 3.500 0 0 1 6.500 4ZM8.500 9.500v2M12 7.800v5.400M15.500 9.500v2"/>'),
             ("I_SINVOZ", f'<path {_L} d="M10 4h7.500A3.500 3.500 0 0 1 21 7.500v6q0 1-.5 1.800M16.500 17H12l-4.500 4V17h-1A3.500 3.500 0 0 1 3 13.500v-6q0-1.300 1-2.300M3.500 3.500l17 17"/>'),
             ("I_GIRO", f'<path {_L} d="M4 12a8 8 0 0 1 14-5.300M20 3v4.500h-4.500M20 12a8 8 0 0 1-14 5.300M4 21v-4.500h4.500"/>'),
             ("I_CANDADO", '<rect x="5" y="10.500" width="14" height="10" rx="2.500" fill="#fff"/>' + f'<path {_L} d="M8 10V7.500a4 4 0 0 1 8 0V10"/>'),
             ("I_LUZ", '<path fill="#fff" d="M7 2.500h10v3.200l-2.500 3.600V20a1.500 1.500 0 0 1-1.500 1.500h-2A1.500 1.500 0 0 1 9.500 20V9.300L7 5.700Z"/>'),
             ("I_PLAY", '<path fill="#fff" d="M7 4.300c0-1 1.100-1.600 1.900-1l11 7.700a1.200 1.200 0 0 1 0 2l-11 7.700c-.8.6-1.900 0-1.900-1Z"/>'),
             ("I_PAUSA", '<path fill="#fff" d="M6 4h4.500v16H6ZM13.500 4H18v16h-4.500Z"/>')):
    masc(n, svg(f'<svg {X} viewBox="-1 -1 26 26">{d}</svg>', 40, 40))


# ---- botones completos sobre negro, RGB565
def boton(nombre, tam, fondo, tinta, dibujo, ic):
    o = (tam - ic) / 2
    s = (f'<svg {X} viewBox="0 0 {tam} {tam}"><rect width="{tam}" height="{tam}" fill="#000"/><circle cx="{tam/2}" cy="{tam/2}" r="{tam/2}" fill="{fondo}"/>'
         f'<g transform="translate({o} {o}) scale({ic/24})" color="{tinta}">{dibujo}</g></svg>')
    a = np.asarray(svg(s, tam, tam).convert("RGB")).astype(np.uint16)
    p = ((a[..., 0] >> 3) << 11) | ((a[..., 1] >> 2) << 5) | (a[..., 2] >> 3)
    cab.append(f"constexpr Masc {nombre}{{{agrega(p.astype('<u2').tobytes())},{tam},{tam}}};")


T = 'fill="none" stroke="currentColor" stroke-linecap="round" stroke-linejoin="round"'
boton("B_MIC", 104, FONDO_BTN, ACENTO, f'<g {T} stroke-width="2.2"><rect x="8.5" y="2.5" width="7" height="12" rx="3.5"/><path d="M5 11.5a7 7 0 0 0 14 0M12 18.5v3"/></g>', 48)
boton("B_PLAY", 112, ACENTO, TINTA, '<path fill="currentColor" d="M7 4.3c0-1 1.1-1.6 1.9-1l11 7.7a1.2 1.2 0 0 1 0 2l-11 7.7c-.8.6-1.9 0-1.9-1Z"/>', 52)
boton("B_PAUSA", 112, ACENTO, TINTA, '<path fill="currentColor" d="M6 4h4.500v16H6ZM13.500 4H18v16h-4.500Z"/>', 52)
boton("B_MIC2", 100, ACENTO, TINTA, f'<g {T} stroke-width="2.2"><rect x="8.5" y="2.5" width="7" height="12" rx="3.5"/><path d="M5 11.5a7 7 0 0 0 14 0M12 18.5v3"/></g>', 46)
boton("B_NO", 100, FONDO_BTN, CREMA, f'<path {T} stroke-width="2.8" d="M6 6l12 12M18 6L6 18"/>', 46)
boton("B_SI", 100, ACENTO, TINTA, f'<path {T} stroke-width="3" d="M5 12.5l4.500 4.500L19 7.500"/>', 50)

# ---- letras: 4 bits por pixel
letras = [chr(c) for c in range(32, 127)] + [chr(c) for c in range(161, 256)] + list("–—‘’“”…·•")
letras = sorted(set(letras), key=ord)
cab.append("struct Letra{uint16_t u; uint8_t w,h; int8_t x,y; uint8_t av; uint32_t pos;}; struct Fuente{const Letra*l; uint16_t n; uint8_t asc;};")
for nombre, tam, peso in (("F30", 30, 700), ("F22", 22, 500), ("F28", 28, 600), ("F56", 56, 700)):
    f = fuente(tam, peso); asc, _ = f.getmetrics(); filas = []
    for c in (letras if tam < 50 else sorted("0123456789$.,% kM—")):
        x0, y0, x1, y1 = f.getbbox(c); w, h = max(0, x1 - x0), max(0, y1 - y0); p = 0
        if w and h:
            im = Image.new("L", (w, h)); ImageDraw.Draw(im).text((-x0, -y0), c, font=f, fill=255)
            a = (np.asarray(im).astype(int) * 15 + 127) // 255
            if w % 2: a = np.pad(a, ((0, 0), (0, 1)))
            p = agrega((a[:, ::2] | a[:, 1::2] << 4).astype(np.uint8).tobytes())
        filas.append(f"{{{ord(c)},{w},{h},{x0},{y0},{round(f.getlength(c))},{p}}}")
    cab.append(f"static const Letra {nombre}_L[]={{{','.join(filas)}}};\nstatic const Fuente {nombre}{{{nombre}_L,{len(filas)},{asc}}};")

# ---- pantalla principal: números grandes y logo de Gentle Shell (de Gentleman Programming, ver arte/gentle-shell)
f = fuente(104, 700); asc, _ = f.getmetrics(); filas = []
for c in sorted("0123456789:-"):
    x0, y0, x1, y1 = f.getbbox(c); w, h = x1 - x0, y1 - y0; im = Image.new("L", (w + w % 2, h)); ImageDraw.Draw(im).text((-x0, -y0), c, font=f, fill=255)
    a = (np.asarray(im).astype(int) * 15 + 127) // 255
    filas.append(f"{{{ord(c)},{w},{h},{x0},{y0},{round(f.getlength(c))},{agrega((a[:, ::2] | a[:, 1::2] << 4).astype(np.uint8).tobytes())}}}")
cab.append(f"static const Letra F104_L[]={{{','.join(filas)}}};\nstatic const Fuente F104{{F104_L,{len(filas)},{asc}}};")


def foto(nombre, im):
    a = np.clip(np.asarray(im.convert("RGB")).astype(int), 0, 255); a = np.where(a.max(-1, keepdims=True) < 12, 0, a)
    cab.append(f"constexpr Masc {nombre}{{{agrega((((a[..., 0] >> 3) << 11) | ((a[..., 1] >> 2) << 5) | (a[..., 2] >> 3)).astype('<u2').tobytes())},{im.width},{im.height}}};")


rosa = Image.open(ARTE / "gentle-shell/rosa.png").convert("RGB").crop((44, 16, 218, 236)); lienzo = Image.new("RGB", (400, 300)); lienzo.paste(rosa, (134, 60))
lienzo = lienzo.rotate(-20, Image.BICUBIC, center=(200, 278)).resize((264, 198), Image.LANCZOS); foto("ROSA", lienzo.crop((110, 20, 240, 190)))   # pisa en (22, 163)
foto("LETRERO_GS", svg((ARTE / "gentle-shell/letrero.svg").read_text(), 244, 44))

(SAL / "arte.bin").write_bytes(blob)
(SAL / "arte.h").write_text("// Generado por herramientas/hacer_arte.py: no editar\n#pragma once\n#include <stdint.h>\n"
    'extern const uint8_t ARTE[] asm("_binary_src_arte_bin_start");\n' + "\n".join(cab) + "\n")
print("arte.bin", len(blob) // 1024, "KB")
