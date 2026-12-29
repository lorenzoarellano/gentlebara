# /// script
# dependencies = ["pillow", "numpy", "resvg-py", "scipy", "svgelements"]
# ///
"""Sprites de La manada, hechos doblando los trazos de arte/logo.svg (nada se redibuja).
Uso: uv run herramientas/manada.py   ->  arte/manada/*.png (tiras), hoja.png y manada.gif"""
import io, math, re
from pathlib import Path
import numpy as np, resvg_py
from PIL import Image, ImageDraw, ImageFont
from scipy import ndimage as nd
from svgelements import Path as Trazo, Move

R = Path(__file__).resolve().parent.parent; ARTE = R / "arte"; SAL = ARTE / "manada"; SAL.mkdir(exist_ok=True)
VX, VY, VW, VH, E = 150, 324.6, 250, 270, 3        # ventana del dibujo (unidades del logo) y escala interna
CW, CH, N = 250, 270, 12                            # celda final y cuadros por estado
ROSA, AMBAR, MENTA = "#F095C8", "#F2B86D", "#B4E7C7"

def puntos(d):
    sale = []
    for sub in Trazo(d).as_subpaths():
        q = []
        for s in Trazo(sub):
            if isinstance(s, Move): continue
            n = max(2, int(s.length(error=1e-3) / .8) + 1)
            q += [(p.x, p.y) for p in (s.point(i / n) for i in range(n))]
        sale.append(np.array(q))
    return sale

CUERPO, OJO, NARIZ = (puntos(d) for d in re.findall(r'<path class="st0" d="([^"]+)"/>', (ARTE / "logo.svg").read_text())[:3])
CO, CN = np.array([243, 409.5]), np.array([295, 421])

def suave(a, b, v): t = np.clip((v - a) / (b - a), 0, 1); return t * t * (3 - 2 * t)

def dobla(p, giro=0, oreja=0, respira=0, bebe=False, hx=0, hy=0):
    p = np.array(p, float).reshape(-1, 2); x, y = p[:, 0].copy(), p[:, 1].copy()
    if oreja:                                       # orejas: crecen hacia arriba
        w = suave(400, 372, y) * (suave(262, 255, x)); y -= oreja * w
    if bebe:                                        # proporciones de cría: hocico corto, cabezota, cuerpo chiquito
        h = suave(474, 452, y); c = suave(560, 425, y)
        x = np.where(x > 258, 258 + (x - 258) * (1 - .30 * h), x)
        y0 = 462; y = np.where(y < y0, y0 + (y - y0) * 1.16, y0 + (y - y0) * .60)
        x = 250 + (x - 250) * (.80 + .34 * c); y += 597.6 - (y0 + 133.5 * .60)
    piv = (238, 545 if bebe else 462); alto = piv[1] + 14
    w = suave(alto, alto - 52, y); a = math.radians(giro) * w      # la cabeza gira; el cuello se dobla suave
    dx, dy = x - piv[0], y - piv[1]
    x, y = piv[0] + dx * np.cos(a) - dy * np.sin(a) + hx * w, piv[1] + dx * np.sin(a) + dy * np.cos(a) + hy * w
    y = 595.5 + (y - 595.5) * (1 + respira)
    return np.stack([x, y], -1)

def linea(p, cierra=False): return "M" + "L".join(f"{a:.2f} {b:.2f}" for a, b in p) + ("Z" if cierra else "")

def raster(cont):
    s = f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="{VX} {VY} {VW} {VH}">{cont}</svg>'
    return Image.open(io.BytesIO(bytes(resvg_py.svg_to_bytes(svg_string=s, width=CW * E, height=CH * E)))).convert("RGBA").resize((CW * E, CH * E))

def silueta(im, radio=20, p=70):
    g = np.asarray(im)[..., 3] / 255; m = np.pad(g > .4, p); col = np.flatnonzero(m[-p - 4]); m[-p:, col.min():col.max()] = True
    c = nd.binary_fill_holes(nd.distance_transform_edt(~m) <= radio); s = (nd.distance_transform_edt(c) > radio + 2)[p:-p, p:-p]
    l, a = np.where(s, g, 1) * 255, np.where(s, 1, g) * 255
    return Image.fromarray(np.stack([l, l, l, a], -1).astype(np.uint8), "RGBA")

def ojos(tipo, bebe):
    k = 1.55 if bebe else 1; t = np.linspace(0, 1, 14); r = 6.5 * k; g = 4.2 if bebe else 3
    if tipo == "abierto": return [((q - CO) * k + CO, None) for q in OJO]
    if tipo == "grande": return [((q - CO) * k * 1.3 + CO, None) for q in OJO]
    if tipo == "x": return [(CO + np.array([[-r, -r], [r, r]]) * .85, g), (CO + np.array([[-r, r], [r, -r]]) * .85, g)]
    s = {"cerrado": 1, "feliz": -1}[tipo]
    return [(CO + np.stack([(t * 2 - 1) * r, s * (np.sin(t * math.pi) * r * .8 - r * .35)], -1), g)]

def capi(ojo="abierto", bebe=False, extra="", **w):
    f = lambda q: dobla(q, bebe=bebe, **w); g = 3.2 if bebe else 0
    st = f'fill="#fff" stroke="#fff" stroke-width="{g}" stroke-linejoin="round"'
    c = f'<path fill-rule="nonzero" {st} d="{"".join(linea(f(q), True) for q in CUERPO)}"/>'
    c += f'<path {st} d="{"".join(linea(f((q - CN) * (1.2 if bebe else 1) + CN), True) for q in NARIZ)}"/>'
    for q, gr in ojos(ojo, bebe):
        c += f'<path fill="#fff" d="{linea(f(q), True)}"/>' if gr is None else f'<path fill="none" stroke="#fff" stroke-width="{gr}" stroke-linecap="round" stroke-linejoin="round" d="{linea(f(q))}"/>'
    return silueta(raster(c))

def mueve(im, dy=0, sy=1, dx=0, giro=0):
    w, h = im.size
    if sy != 1: q = im.resize((w, round(h * sy)), Image.LANCZOS); im = Image.new("RGBA", (w, h)); im.paste(q, (0, h - q.height))
    if giro: im = im.rotate(giro, Image.BICUBIC, center=(w * .42, h))
    if dx or dy: q = Image.new("RGBA", (w, h)); q.paste(im, (round(dx * E), round(dy * E))); im = q
    return im

def video(nombre, i):
    im = Image.open(ARTE / f"{nombre}.png").convert("RGBA"); w = im.width // 8; h = 331; q = im.crop((i % 8 * w, i // 8 * h, i % 8 * w + w, i // 8 * h + h))
    a = np.asarray(q).copy(); a[:3, :, 3] = 0; a[..., :3] = np.clip(a[..., :3] * (255 / 243), 0, 255)
    q = Image.fromarray(a).resize((round(254.5 * E), round(247.7 * E)), Image.LANCZOS); f = Image.new("RGBA", (CW * E, CH * E)); f.paste(q, (round((143.9 - VX) * E), round((347.8 - VY) * E))); return f

def junta(*c):
    f = Image.new("RGBA", (CW * E, CH * E))
    for q in c: f.alpha_composite(q if isinstance(q, Image.Image) else raster(q))
    return f

# ---- accesorios: mismos trazos blancos redondeados
def chispa(x, y, r, c): return f'<path fill="{c}" transform="translate({x} {y}) scale({r / 12}) translate(-12 -12)" d="M12 0c1.5 8 4 10.500 12 12-8 1.500-10.500 4-12 12-1.500-8-4-10.500-12-12C8 10.500 10.500 8 12 0Z"/>'
def compu(i, x=351, k=1.06):
    l = "".join(f'<path d="M{9 + 2 * j} {-29 + j * 7}h{[9, 15, 12, 7][(i // 2 + j) % 4]}" stroke="{[ROSA, MENTA, AMBAR][(i // 2 + j) % 3]}" stroke-width="2.600" stroke-linecap="round"/>' for j in range(3))
    return f'<g transform="translate({x} 592) scale({k})" stroke-linejoin="round"><path d="M4 -37H36L42 -4H10Z" fill="#000" stroke="#fff" stroke-width="3.600"/>{l}<path d="M2 0H42" stroke="#fff" stroke-width="5.500" stroke-linecap="round"/></g>'
def ondas(x, y, i, c=ROSA, lado=1): return "".join(f'<path fill="none" stroke="{c}" stroke-width="4" stroke-linecap="round" opacity="{max(.12, 1 - ((i / 4 - j) % 3) / 2.200):.2f}" d="M{x + lado * j * 10} {y - 8 - j * 6}q{lado * (7 + j * 2)} {8 + j * 6} 0 {16 + j * 12}"/>' for j in range(3))
def zetas(i, x, y, k=1):
    s = ""
    for j in range(3):
        f = (i / N + j / 3) % 1; r = (4 + 7 * f) * k; X, Y = x + 26 * f * k, y - 44 * f * k
        s += f'<path fill="none" stroke="#fff" stroke-width="{3 * k}" stroke-linecap="round" stroke-linejoin="round" opacity="{math.sin(f * math.pi):.2f}" d="M{X - r / 2} {Y - r / 2}h{r}l{-r} {r}h{r}"/>'
    return s
def aviso(i, x=322, y=368):
    b = 1 + .08 * math.sin(i / N * 4 * math.pi)
    return f'<g transform="translate({x} {y}) scale({b})"><circle r="19" fill="{AMBAR}"/><path d="M0 -10V2" stroke="#1A0D15" stroke-width="5.500" stroke-linecap="round"/><circle cy="10.500" r="3.200" fill="#1A0D15"/></g>'
def mareo(i, x, y, k=1): return "".join(chispa(x + 34 * k * math.cos(a), y + 9 * k * math.sin(a), (5 + 2 * math.sin(a)) * k, AMBAR) for a in (2 * math.pi * (i / N + j / 3) for j in range(3)))

def salto(i, alto):                                  # se agacha, brinca y amortigua
    t = i / N
    if t < .2: return 0, 1 - .09 * math.sin(t / .2 * math.pi)
    if t < .75: return -alto * math.sin((t - .2) / .55 * math.pi), 1.03
    return 0, 1 - .08 * math.sin((t - .75) / .25 * math.pi)

def estados():
    s = lambda i, k=1, f=0: math.sin(2 * math.pi * (k * i / N) + f)
    yield "lista", [capi("cerrado" if i == 8 else "abierto", giro=1.500 * s(i), respira=.012 * s(i)) for i in range(N)]
    yield "trabaja", [junta(capi("cerrado" if i == 5 else "abierto", giro=9 + 2 * s(i, 3), hy=1 * s(i, 3)), compu(i)) for i in range(N)]
    yield "te_necesita", [junta(video("escucha", 13 + i), aviso(i)) for i in range(N)]
    yield "te_escucha", [junta(capi("grande", giro=-5 + 1.500 * s(i), oreja=9 + 3 * s(i, 2)), ondas(192, 385, N - i, ROSA, -1)) for i in range(N)]
    yield "habla", [junta(capi("abierto", giro=-3 + 3 * s(i, 2), respira=.01 * s(i, 2)), ondas(322, 430, i, MENTA)) for i in range(N)]
    q = capi("feliz", giro=-8); v = []
    for i in range(N):
        y, e = salto(i, 22); v.append(junta(mueve(q, y, e), *(chispa(x, Y, 5 + 5 * abs(s(i, 1, f)), c) for x, Y, c, f in ((178, 400, AMBAR, 0), (334, 385, ROSA, 1), (365, 450, MENTA, 2), (165, 480, ROSA, 2.500)))))
    yield "termino", v
    yield "fallo", [junta(capi("x", giro=17 + 1.500 * s(i), hy=5, respira=-.03), mareo(i, 258, 360)) for i in range(N)]
    yield "duerme", [junta(video("duerme", round(8 + 5 * (1 - math.cos(2 * math.pi * i / N)) / 2)), zetas(i, 318, 400, 1.200)) for i in range(N)]
    b = lambda o, **w: capi(o, bebe=True, **w)
    yield "cria_lista", [b("cerrado" if i == 8 else "abierto", giro=3 * s(i), respira=.015 * s(i, 2)) for i in range(N)]
    q = b("abierto", giro=-3); v = []
    for i in range(N): y, e = salto(i, 16); v.append(mueve(q, y, e, giro=-3 * s(i)))
    yield "cria_sigue", v
    yield "cria_trabaja", [junta(b("cerrado" if i == 5 else "abierto", giro=7 + 3 * s(i, 3)), compu(i, 342, 1.05)) for i in range(N)]
    q = b("feliz", giro=-7); v = []
    for i in range(N): y, e = salto(i, 34); v.append(junta(mueve(q, y, e), *(chispa(x, Y, 5 + 5 * abs(s(i, 1, f)), c) for x, Y, c, f in ((176, 460, AMBAR, 0), (345, 440, ROSA, 1), (356, 510, MENTA, 2)))))
    yield "cria_termino", v
    yield "cria_fallo", [junta(b("x", giro=13 + 2 * s(i), respira=-.04), mareo(i, 262, 404, .95)) for i in range(N)]
    yield "cria_duerme", [junta(b("cerrado", giro=12 + 1.500 * s(i), respira=-.05 + .015 * s(i)), zetas(i, 318, 460)) for i in range(N)]

NOMBRES = dict(lista="Lista", trabaja="Trabajando", te_necesita="Te necesita", te_escucha="Te escucha", habla="Te responde", termino="¡Terminó!", fallo="Algo falló", duerme="Dormida",
               cria_lista="Cría lista", cria_sigue="Cría siguiendo", cria_trabaja="Cría trabajando", cria_termino="Cría: ¡terminó!", cria_fallo="Cría: falló", cria_duerme="Cría dormida")
if __name__ == "__main__":
    todo = {}
    for n, cs in estados():
        cs = [c.resize((CW, CH), Image.LANCZOS) for c in cs]; todo[n] = cs
        t = Image.new("RGBA", (CW * N, CH))
        for i, c in enumerate(cs): t.paste(c, (i * CW, 0))
        t.save(SAL / f"{n}.png")
    ft = ImageFont.truetype(str(ARTE / "fuentes/Figtree.ttf"), 20); ft.set_variation_by_axes([600]); H = CH + 46; cuadros = []
    for i in range(N):
        h = Image.new("RGB", (CW * 5 - 10, H * 3), "#000"); d = ImageDraw.Draw(h)
        orden = list(todo); filas = [orden[:4], orden[4:8], orden[8:]]
        h = Image.new("RGB", (CW * 4, H * 2 + 230), "#0a0709"); d = ImageDraw.Draw(h)
        for r in range(2):
            for c, n in enumerate(filas[r]): h.paste(todo[n][i], (c * CW, r * H + 6), todo[n][i]); d.text((c * CW + CW / 2, r * H + CH + 24), NOMBRES[n], font=ft, anchor="mm", fill="#F6EFF3")
        w = CW * 4 // 6; fp = ImageFont.truetype(str(ARTE / "fuentes/Figtree.ttf"), 16); fp.set_variation_by_axes([600])
        for c, n in enumerate(filas[2]):
            q = todo[n][i].resize((w, w * CH // CW), Image.LANCZOS); h.paste(q, (c * w, H * 2 + 6), q); d.text((c * w + w / 2, H * 2 + 204), NOMBRES[n], font=fp, anchor="mm", fill="#F095C8")
        cuadros.append(h)
    cuadros[4].save(SAL / "hoja.png"); cuadros[0].save(SAL / "manada.gif", save_all=True, append_images=cuadros[1:], duration=100, loop=0)
    print(len(todo), "estados,", len(todo) * N, "cuadros")
