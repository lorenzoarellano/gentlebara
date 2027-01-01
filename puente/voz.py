"""La voz de Gentlebara: Paulina, de macOS, un poco más aguda. Se hace en tu Mac, sin internet; el texto no sale de ella."""
import array, base64, math, re, subprocess, tempfile, threading, time, wave
from pathlib import Path

VOZ, TONO, RITMO = "Paulina", 1.2, 150      # se graba más lenta y se toca más rápido: así sube el tono y queda a velocidad normal
HZ = 16000


def crea(texto):
    """Devuelve la frase como audio de 16 kHz, 16 bits, un canal."""
    with tempfile.TemporaryDirectory() as t:
        a, b, c = (str(Path(t) / n) for n in ("a.wav", "b.wav", "c.wav"))
        subprocess.run(["say", "-v", VOZ, "-r", str(RITMO), "-o", a, "--data-format=LEI16@22050", "-f", "-"], input=texto, text=True, check=True, timeout=30)
        with wave.open(a) as w: n, d = w.getframerate(), w.readframes(w.getnframes())
        with wave.open(b, "wb") as w: w.setnchannels(1); w.setsampwidth(2); w.setframerate(round(n * TONO)); w.writeframes(d)
        subprocess.run(["afconvert", "-f", "WAVE", "-d", f"LEI16@{HZ}", "-q", "127", b, c], check=True, timeout=30)
        with wave.open(c) as w: return ajusta(array.array("h", w.readframes(w.getnframes())))


def ajusta(x, corte=300, tope=.85):
    """Quita los graves, que una bocina chica no puede tocar y solo la hacen vibrar, y empareja el volumen."""
    w = 2 * math.pi * corte / HZ; c, al = math.cos(w), math.sin(w) / math.sqrt(2); a0 = 1 + al; b0, b1, a1, a2 = (1 + c) / 2 / a0, -(1 + c) / a0, -2 * c / a0, (1 - al) / a0
    x1 = x2 = y1 = y2 = 0.0; y = [0.0] * len(x)
    for i, v in enumerate(x): q = b0 * (v + x2) + b1 * x1 - a1 * y1 - a2 * y2; x2, x1, y2, y1 = x1, v, y1, q; y[i] = q
    g = tope * 32767 / max(1.0, max(map(abs, y), default=1.0)); return array.array("h", (int(v * g) for v in y)).tobytes()


PASO = [7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767]
CAMBIO = (-1, -1, -1, -1, 2, 4, 6, 8)


def pedazos(audio, n=640):
    """El audio en renglones para la placa: 40 ms cada uno, a la cuarta parte de su tamaño (IMA ADPCM)."""
    x = array.array("h", audio); x.extend([0] * (-len(x) % n)); v = p = 0
    for i in range(0, len(x), n):
        b = bytearray((v & 0xFFFF).to_bytes(2, "little") + bytes((p, 0))); bajo = 0
        for k in range(n):
            s = PASO[p]; d = x[i + k] - v; q = 8 if d < 0 else 0; d = abs(d); e = s >> 3
            if d >= s: q |= 4; d -= s; e += s
            if d >= s >> 1: q |= 2; d -= s >> 1; e += s >> 1
            if d >= s >> 2: q |= 1; e += s >> 2
            v = max(-32768, min(32767, v - e if q & 8 else v + e)); p = max(0, min(88, p + CAMBIO[q & 7]))
            if k & 1: b.append(bajo | q << 4)
            else: bajo = q
        yield "R " + base64.b64encode(b).decode()


def hablable(texto, cabe=240):
    """Lo que vale la pena decir en voz alta: las primeras frases, sin código, tablas, ligas ni símbolos."""
    x = re.sub(r"```.*?(```|\Z)", "\n\0\n", str(texto), flags=re.S); falta = "\0" in x; ls = []
    x = re.sub(r"!?\[([^\]\n]*)\]\([^)\n]*\)", r"\1", x); x = re.sub(r"https?://\S+", "", x)
    for l in x.replace("\0", "").split("\n"):
        if l.lstrip().startswith("|"): falta = True; continue
        l = re.sub(r"^\s*(#+|>+|[-*+•]|\d+[.)])\s+", "", l); l = re.sub(r"[*`#\[\]{}<>|~\\]|[\U0001F000-\U0001FAFF\u2190-\u21FF\u2300-\u27BF\u2B00-\u2BFF\uFE0F\u200D]", "", l); l = " ".join(l.split())
        if re.search(r"\w", l): ls.append(l if l[-1] in ".!?…" else l.rstrip(":;,") + ".")
    fr = re.split(r"(?<=[.!?…])\s+", " ".join(ls)) if ls else []; sale = ""
    while fr and len(sale) + len(fr[0]) < cabe: sale = (sale + " " + fr.pop(0)).strip()
    if fr and not sale: sale = fr[0][:cabe].rsplit(" ", 1)[0].rstrip(",;:") + "…"
    if not sale: return "Listo. Te lo dejé escrito."
    return sale + (" Lo demás te lo dejé escrito." if fr or falta else "")


class Boca:
    """Dice una frase a la vez. Si llega otra, o la callan, la anterior se corta."""
    def __init__(self, manda, di=print): self.manda, self.di, self.turno, self.hasta = manda, di, 0, 0

    @property
    def suena(self): return time.monotonic() < self.hasta

    def dice(self, texto): self.calla(); threading.Thread(target=self._dice, args=(self.turno, texto), daemon=True).start()
    def calla(self): self.turno += 1; self.hasta = 0
    def lista(self): self.hasta = 0                         # la placa avisa que terminó de sonar

    def _dice(self, n, texto):
        try:
            a = crea(texto); ls = list(pedazos(a))
            if n != self.turno: return
            t = time.monotonic(); self.hasta = t + len(a) / 2 / HZ + 2; self.manda("RI")
            for i, l in enumerate(ls):                      # un poco más rápido de como suena: la placa va juntando
                time.sleep(max(0, t + i * .04 / 1.15 - .5 - time.monotonic()))
                if n != self.turno: return
                self.manda(l)
            self.manda("RF")
        except Exception as e:                              # sin voz, la respuesta sigue en la pantalla
            if n == self.turno: self.hasta = 0
            self.di("no pude hablar:", type(e).__name__)
