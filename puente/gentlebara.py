#!/usr/bin/env -S uv run --script
# /// script
# requires-python = ">=3.13"
# dependencies = ["pyserial"]
# ///
"""Puente de Gentlebara: une la placa (USB o WiFi) con gentle-stream, tus agentes de Gentle Shell y el dictado local de macOS.

Uso:  uv run puente/gentlebara.py            (Ctrl+C para cerrar)
      --puerto /dev/cu.usbmodemXXXX          si hay más de una placa
      --calibrar                             vuelve a ajustar el toque
      --diario RUTA                          escribe un registro sin lo que dictas (lo usa herramientas/arranque.sh)
      --consola                              acepta órdenes de prueba: "foto a.png", "Z x y [x2] [ms] [y2]"
"""
import argparse, base64, contextlib, fcntl, json, logging, logging.handlers, os, queue, signal, struct, subprocess, sys, threading, time, zlib
from multiprocessing.connection import Client
from pathlib import Path

import red, voz
import serial
from serial.tools import list_ports

from manada import FALLO, NECESITA, TERMINO, Consumo, Manada

AQUI = Path(__file__).resolve().parent
BIN = os.environ.get("GENTLE_STREAM") or str(Path.home() / "Library/Application Support/gentle-shell-gpui/toolchain/music/bin/gentle-stream")
CORRE = (Path(os.environ["XDG_RUNTIME_DIR"]) / "gentle-stream" if os.environ.get("XDG_RUNTIME_DIR")
         else Path(os.environ.get("XDG_CACHE_HOME") or Path.home() / ".cache") / "gentle-stream" / "run")
BARRAS = 20
HISTORIAL = AQUI.parent / "datos/canciones.json"   # estilos completos: volver a ponerlos no gasta tokens
LIBRO = None                                      # registro del arranque automático, máximo 1 MB


def di(*a):
    if LIBRO: LIBRO.info(" ".join(map(str, a)))
    else: print(time.strftime("%H:%M:%S"), *a, flush=True)


def dicho(s): return "(texto omitido)" if LIBRO else s


def ctl(*a, espera=20):
    """Orden pública de gentle-stream; devuelve su JSON."""
    try:
        r = subprocess.run([BIN, "ctl", *a, "--json"], capture_output=True, text=True, timeout=espera)
        return json.loads((r.stdout.strip() or r.stderr.strip()).splitlines()[-1])
    except (OSError, subprocess.TimeoutExpired, ValueError, IndexError) as e:
        return {"ok": False, "error": type(e).__name__}


class Cuentas:
    """Rehace las cuentas de tokens en su propio hilo, sin frenar la música."""
    def __init__(self, manada):
        self.l = []; c = Consumo(AQUI.parent / "datos/plan.json")
        def vueltas():
            while True:
                try: self.l = c.lineas(manada.plan)
                except Exception as e: di("consumo:", type(e).__name__, e)
                time.sleep(10)
        threading.Thread(target=vueltas, daemon=True).start()


class Musica:
    """Socket interno de gentle-stream: rápido, pero podría cambiar con una actualización."""
    def __init__(self): self.c, self.proximo = None, 0

    def pide(self, cmd, **k):
        if not self.c:
            if time.monotonic() < self.proximo: return None
            try: self.c = Client(str(CORRE / "player.sock"), family="AF_UNIX", authkey=(CORRE / "authkey").read_bytes())
            except Exception: self.proximo = time.monotonic() + 2; return None
        try:
            self.c.send_bytes(json.dumps({"cmd": cmd, **k}).encode())
            if not self.c.poll(3): raise TimeoutError
            r = json.loads(self.c.recv_bytes())
            return r.get("state") or {} if r.get("ok") else None
        except Exception:
            try: self.c.close()
            except Exception: pass
            self.c = None; return None


class Oido:
    """Una sesión de dictado con puente/oido."""
    def __init__(self):
        self.texto, self.final, self.cambio, self.ini = "", False, time.monotonic(), time.monotonic()
        self.p = subprocess.Popen([str(AQUI / "oido"), "es-MX"], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
        self.voz = queue.Queue(); self.nuevo = False
        threading.Thread(target=self._lee, daemon=True).start(); threading.Thread(target=self._da, daemon=True).start()

    def _da(self):
        try:
            while (d := self.voz.get()) is not None: self.p.stdin.write(d); self.p.stdin.flush()
            self.p.stdin.close()
        except OSError: pass

    def _lee(self):
        for l in self.p.stdout:
            tipo, _, s = l.decode(errors="replace").strip().partition(" ")
            if tipo in "pf" and s and s != self.texto: self.texto, self.cambio, self.nuevo = s, time.monotonic(), True
            if tipo == "e": di("oído:", s)
        self.final = True

    def cierra(self): self.voz.put(None)
    def mata(self): self.voz.put(None); self.p.kill()


class Canciones:
    """Lo que has pedido, de lo más nuevo a lo más viejo."""
    def __init__(self):
        try: self.l = json.loads(HISTORIAL.read_text())
        except (OSError, ValueError): self.l = []

    @staticmethod
    def clave(e): return (e["name"], e.get("mood", ""))

    def anota(self, e):
        if not e.get("mood") or any(self.clave(x) == self.clave(e) for x in self.l): return False
        self.l = [e, *self.l][:40]; HISTORIAL.parent.mkdir(exist_ok=True)
        tmp = HISTORIAL.with_suffix(".tmp"); tmp.write_text(json.dumps(self.l, ensure_ascii=False, indent=1)); tmp.replace(HISTORIAL); return True


def corta(s, n):
    return " ".join(str(s).split()).encode()[:n].decode(errors="ignore")


class Puente:
    def __init__(self, s):
        self.s, self.m, self.cola = s, Musica(), queue.Queue()
        self.oido = None; self.oyendo = self.enviar = self.pausada = False
        self.vol = None; self.titulo = None; self.fin = queue.Queue(); self.fotos = {}; self.lados = (368, 448); self.foto = None; self.vivo = True; self.ya = False; self.can = Canciones(); self.estilo = None; self.listar = True
        self.para = None; self.antes = {}; self.sale = {}   # para: agente al que le hablas
        self.turno = threading.Lock(); self.boca = voz.Boca(self.manda, di); self.voz = True; self.baja = None      # baja: el volumen que tenía la música antes de hablar
        self.mira = self.vista = None                    # mira: de quién es la pregunta abierta en la placa
        threading.Thread(target=self._lee, daemon=True).start()

    def manda(self, l):
        with self.turno: self.s.write((l + "\n").encode())      # la voz se manda desde otro hilo

    def _lee(self):
        b = b""
        try:
            while self.vivo:
                b += self.s.read(max(1, self.s.in_waiting))
                *ls, b = b.split(b"\n")
                for l in ls: self.cola.put(l.strip())
        except (OSError, ValueError, serial.SerialException, TypeError): self.cola.put(None)

    # ---- órdenes que llegan de la placa
    def atiende(self, l):
        if l is None: raise serial.SerialException("se desconectó la placa")
        if l == b"~" or l.startswith(b"red "): return      # latido del WiFi; avisos del configurador
        if l.startswith(b"A "):
            if self.oido and self.oyendo:
                try: self.oido.voz.put(base64.b64decode(l[2:], validate=True))
                except ValueError: pass
            return
        if l.startswith(b"J "): self.fotos = {}; self.lados = tuple(map(int, l[2:].split())); return
        if l.startswith(b"I "): return self._foto(l)
        o = l.decode(errors="replace")
        if o.startswith("vol "): self.vol = int(o[4:]); return
        if o.startswith("hola"): self.voz = "voz=0" not in o
        if o.startswith(("fps", "hola")):
            if ARGS.consola: di("placa:", o)
            return
        if not (LIBRO and (o.startswith("toque") or len(o) > 90)): di("placa:", o)      # una línea larga y suelta es voz cortada: no se guarda
        if o.startswith(("toque", "calibra")): return
        if o.startswith("voz lista"): return self.boca.lista()
        if o in ("voz 0", "voz 1"): self.voz = o == "voz 1"
        if o in ("voz 0", "silencio", "rec") or o.startswith("habla "): self.boca.calla()
        self.ya = True                                   # refresca la placa de inmediato
        if o == "lista": self.listar = True; return
        if o.startswith("pon "):
            i = int(o[4:])
            if i < len(self.can.l) and self.m.pide("set_style", style=self.can.l[i]) is not None:
                self.m.pide("next"); self.m.pide("play")      # next la hace entrar de inmediato
            else: self.manda("E No pude poner esa canción")
            return
        if o in ("toggle", "next"):
            if self.m.pide(o) is None:
                self.manda("T Un momento…\tabriendo gentle-stream"); r = ctl("start")
                if not r.get("ok"): return self.manda("E No pude abrir gentle-stream")
                self.m.proximo = 0; self.m.pide("play")
        elif o == "rec":
            if self.oido: self.oido.mata()
            e = self.m.pide("state")
            if e and e.get("playing"): self.m.pide("pause"); self.pausada = True    # que no se cuele la música
            try: self.oido = Oido()
            except OSError: self.oido = None; self.sigue(); return self.manda("E Falta compilar el oído")
            self.para, self.oyendo, self.enviar = None, True, False
        elif o.startswith("habla "):
            i = o[6:].strip(); no = MANADA.puede(i)
            if no: return self.manda("E " + no)
            if self.oido: self.oido.mata()
            e = self.m.pide("state")
            if e and e.get("playing"): self.m.pide("pause"); self.pausada = True
            try: self.oido = Oido()
            except OSError: self.oido = None; self.sigue(); return self.manda("E Falta compilar el oído")
            self.para, self.oyendo, self.enviar = i, True, False
        elif o == "suelta" and self.oido and self.para: self.calla(); self.enviar = True
        elif o.startswith("mira "): self.mira, self.vista = o[5:].strip(), None; self.pregunta()
        elif o == "deja": self.mira = None
        elif o.startswith("contesta "):
            _, clave, n = o.split()
            if self.mira and MANADA.contesta(self.mira, clave, int(n)): di("respuesta enviada al agente")
            else: self.manda("E La pregunta cambió, léela otra vez")
        elif o == "anula":
            if self.para and self.oido: self.oido.mata(); self.oido = None; self.oyendo = self.enviar = False; self.sigue()
            elif MANADA.anula(): di("mensaje cancelado, no se envió")
            self.para = None; self.manda("B 0")
        elif o == "cancel":
            if self.oido: self.oido.mata()
            self.oido = None; self.oyendo = self.enviar = False; self.sigue()
        elif o == "send" and self.oido:
            self.calla(); self.enviar = True

    def sigue(self):
        if self.pausada: self.m.pide("play"); self.pausada = False

    def musica_baja(self, e):
        """Mientras habla, la música suena de fondo; al terminar vuelve a como estaba."""
        v = e["volume"]
        if self.boca.suena and self.baja is None and e["playing"] and v > .02: self.baja = v, v * .3; self.m.pide("set_volume", volume=v * .3)
        elif not self.boca.suena and self.baja: self.musica_sube(v)
        return self.baja[0] if self.baja else v

    def musica_sube(self, v=None):
        (antes, puse), self.baja = self.baja, None
        if v is None or abs(v - puse) < .02: self.m.pide("set_volume", volume=antes)      # si alguien la movió mientras, se respeta

    def calla(self):
        if self.oyendo: self.oyendo = False; self.manda("F"); self.oido.cierra()

    def dictado(self):
        o = self.oido
        if not o: return
        if o.nuevo: o.nuevo = False; self.manda("H " + corta(o.texto, 240))
        t = time.monotonic()
        if self.para:                                    # walkie-talkie: tu dedo marca el final
            if self.oyendo and (t - o.ini > 60 or o.final): self.calla()
        elif self.oyendo and ((o.texto and t - o.cambio > 1.8) or (not o.texto and t - o.ini > 9) or t - o.ini > 25 or o.final): self.calla()
        if self.enviar and (o.final or t - o.cambio > 6 and t - o.ini > 6):
            self.oido, self.enviar = None, False
            texto = " ".join(o.texto.split())[:800 if self.para else 200]
            para, self.para = self.para, None
            if not texto: self.sigue(); return self.manda("E No te oí, intenta otra vez")
            if para:
                self.sigue(); no = MANADA.puede(para)
                if no: return self.manda("E " + no)
                self.manda("B 1 " + corta(texto, 350)); return MANADA.envia(para, texto)
            di("pidiendo música:", dicho(texto)); self.manda("C " + corta(texto, 240)); self.sigue()
            threading.Thread(target=lambda: self.fin.put(ctl("mood", texto, espera=150)), daemon=True).start()

    # ---- foto de la pantalla en PNG
    def _foto(self, l):
        try: _, y, d = l.split(b" ", 2); d = base64.b64decode(d, validate=True); self.fotos[int(y)] = d
        except ValueError: return
        an, al = self.lados
        if int(y) != al - 1 or not self.foto: return
        crudo = b""
        for y in range(al):
            crudo += b"\0"
            for (p,) in struct.iter_unpack(">H", self.fotos.get(y, bytes(an * 2))):
                crudo += bytes(((p >> 11) * 255 // 31, (p >> 5 & 63) * 255 // 63, (p & 31) * 255 // 31))
        t = lambda k, d: struct.pack(">I", len(d)) + k + d + struct.pack(">I", zlib.crc32(k + d))
        Path(self.foto).write_bytes(b"\x89PNG\r\n\x1a\n" + t(b"IHDR", struct.pack(">IIBBBBB", an, al, 8, 2, 0, 0, 0)) + t(b"IDAT", zlib.compress(crudo)) + t(b"IEND", b""))
        di("foto", self.foto, len(self.fotos), "filas"); self.fotos, self.foto = {}, None

    def nota(self, e):
        """Recuerda el estilo que suena y le manda la lista a la placa cuando cambia."""
        if self.can.anota(e): self.listar = True
        if e != self.estilo: self.estilo = e; self.listar = True
        if not self.listar: return
        self.listar = False; self.manda("N")
        for i, x in enumerate(self.can.l):
            self.manda(f"L {i} {int(self.can.clave(x) == self.can.clave(e))} {corta(x['name'], 78)}\t{corta(x['genre'], 30)} · {round(x['bpm'])} bpm")

    def grupo(self, k, ls, t):
        """Manda un bloque de líneas solo si cambió (o cada 10 s, por si la placa se reinició)."""
        a = self.sale.get(k)
        if ls and (not a or a[0] != ls or t - a[1] > 10):
            for l in ls: self.manda(l)
            self.sale[k] = (ls, t)

    def pregunta(self):
        """Le lleva a la placa la pregunta que está mirando, y le avisa si se contestó o cambió."""
        r = MANADA.quedo()
        if r is not None: self.manda("Q =" if r else "E El agente no aceptó la respuesta"); self.vista = None if not r else "hecha"
        if not self.mira or MANADA.contestada or self.vista == "hecha": return
        q = MANADA.cuestion(self.mira); k = q[0] if q else "-"
        if k == self.vista: return
        self.vista = k
        if not q: return self.manda("Q -")
        self.manda(f"Q {q[0]} {int(q[1])} {len(q[2])} {corta(MANADA.nombre(self.mira), 60) or 'Agente'}\t{q[3].encode()[:2900].decode(errors='ignore')}".replace("\n", " "))
        for i, o in enumerate(q[2]): self.manda(f"O {q[0]} {i} {o}")

    def manada(self, t):
        self.pregunta()
        l = MANADA.lista(); self.grupo("consumo", CUENTAS.l, t)
        self.grupo("manada", ["G -1"] if l is None else [f"g {k} {e} {cr} {i} {corta(n, 60)}\t{corta(li, 44)}\t{corta(d, 150)}" for k, (i, e, cr, n, li, d) in enumerate(l)] + [f"G {len(l)}"], t)
        for i, e, _, n, _, _ in l or []:                 # avisa solo cuando algo cambia
            a, self.antes[i] = self.antes.get(i), e
            if a and a != e and e in (NECESITA, TERMINO, FALLO) and not (MANADA.charla or t - self.antes.get("voz", -9) < 5):
                self.manda({NECESITA: "X Te necesita: ", TERMINO: "X Terminó: ", FALLO: "X Falló: "}[e] + corta(n, 48))
        while not MANADA.avisos.empty():
            est, x = MANADA.avisos.get(); di("walkie-talkie:", {"2": "entregado", "3": "respuesta recibida", "E": x}[est])
            if est == "3": self.antes["voz"] = t; self.manda("X Te respondieron en el walkie-talkie")
            if est == "3" and self.voz and not self.oido: self.boca.dice(voz.hablable(MANADA.dijo or x))
            self.manda(f"E {x}" if est == "E" else f"B {est} {corta(x, 350)}")

    def corre(self, consola):
        prox = tit = man = hora = 0; porred = isinstance(self.s, red.Cable); mira = 0
        while True:
            t = time.monotonic()
            if porred and t > mira:
                mira = t + 1
                if t - self.s.ultimo > 12: raise OSError("la placa dejó de contestar")
                if busca(ARGS.puerto): raise OSError("hay cable: sigo por USB")
            try:
                while True: self.atiende(self.cola.get(timeout=max(.001, min(.02, prox - t))))
            except queue.Empty: pass
            while consola and not consola.empty():
                l = consola.get()
                if l.startswith("foto "): self.foto = l[5:].strip(); self.manda("P")
                else: self.manda(l)
            self.dictado()
            while not self.fin.empty():
                r = self.fin.get(); di("respuesta:", dicho(json.dumps(r, ensure_ascii=False)[:200]) if r.get("ok") else r.get("error"))
                if r.get("ok"): self.m.pide("play"); self.manda("D")
                else: self.manda("E No pude crear esa música")
            if (t := time.monotonic()) > man: man = t + .5; self.manada(t)
            if t > hora: hora = t + 20; self.manda(f"Y {int(time.time() + time.localtime().tm_gmtoff + .5)}")   # la hora local de la Mac
            if self.vol is not None: v, self.vol = self.vol, None; self.baja = None; self.m.pide("set_volume", volume=v / 100)
            t = time.monotonic()
            if t < prox and not self.ya: continue
            self.ya = False
            e = self.m.pide("state", bands=BARRAS)
            if e:
                vol = self.musica_baja(e); est = e["now"]["style"]; self.nota(e["style"]); toca = e["playing"]
                esp = "".join("%02x" % int(max(0, min(1, x)) * 255) for x in (e.get("spectrum") or [0] * BARRAS))
                self.manda(f"S {int(toca)} {round(vol * 100)} {round(est['bpm'])} {esp}")
                titulo = f"T {corta(est['name'], 120)}\t{corta(est['genre'], 60)} · {round(est['bpm'])} bpm"
            else:
                toca = False; self.manda("S 0 0 90 " + "00" * BARRAS); titulo = "T Gentlebara\ttoca para empezar"
            if titulo != self.titulo or t - tit > 2: self.manda(titulo); self.titulo, tit = titulo, t
            prox = t + (1 / 30 if toca else .2)


MALO = [None, 0]                                  # un puerto que no abrió, y hasta cuándo ignorarlo


def busca(fijo):
    return next((p.device for p in list_ports.comports() if (p.device == fijo if fijo else p.vid == 0x303A) and not (p.device == MALO[0] and time.monotonic() < MALO[1])), None)


def oyente(antes):
    """Escucha por WiFi solo si ya lo configuraste. Si la clave cambió, vuelve a empezar."""
    try: m = red.CONF.stat().st_mtime_ns
    except OSError: m = None
    if antes and antes[0] == m: return antes
    if antes and antes[1]: antes[1].close()
    c = red.lee() if m else None
    try: return (m, red.Oyente(c, di) if c else None)
    except OSError as e: di("no pude escuchar por WiFi:", e); return (m, None)


ap = argparse.ArgumentParser(description="Puente de Gentlebara"); ap.add_argument("--puerto"); ap.add_argument("--consola", action="store_true"); ap.add_argument("--calibrar", action="store_true"); ap.add_argument("--diario")
ARGS = ap.parse_args()
if ARGS.diario:
    h = logging.handlers.RotatingFileHandler(ARGS.diario, maxBytes=500_000, backupCount=1, encoding="utf-8")
    h.setFormatter(logging.Formatter("%(asctime)s %(message)s", "%Y-%m-%d %H:%M:%S")); LIBRO = logging.getLogger("puente"); LIBRO.addHandler(h); LIBRO.setLevel(logging.INFO)
def termina(*_): raise KeyboardInterrupt
signal.signal(signal.SIGTERM, termina)
(AQUI.parent / "datos").mkdir(exist_ok=True); candado = open(AQUI.parent / "datos/puente.lock", "w")      # un solo puente a la vez
try: fcntl.flock(candado, fcntl.LOCK_EX | fcntl.LOCK_NB)
except BlockingIOError:
    if not LIBRO: sys.exit("El puente ya está abierto. Si es el del arranque automático: herramientas/arranque.sh estado")
    di("hay otro puente abierto; espero a que cierre")
    try: fcntl.flock(candado, fcntl.LOCK_EX)
    except KeyboardInterrupt: sys.exit(0)
consola = None; MANADA = Manada(di); CUENTAS = Cuentas(MANADA)
if ARGS.consola:
    consola = queue.Queue(); threading.Thread(target=lambda: [consola.put(l.rstrip("\n")) for l in sys.stdin], daemon=True).start()
if not (AQUI / "oido").exists():
    di("compilando el oído (solo la primera vez)…")
    r = subprocess.run(["swiftc", "-O", "-parse-as-library", str(AQUI / "oido.swift"), "-o", str(AQUI / "oido")], capture_output=True, text=True)
    if r.returncode: di("sin dictado: hace falta Xcode y macOS 26\n" + r.stderr[-400:])
avisado = False; oye = None
try:
    while True:
        puerto = busca(ARGS.puerto); p = s = None; oye = oyente(oye)
        if not puerto:
            if not avisado: di("espero a la placa por USB" + (" o WiFi…" if oye[1] else "…")); avisado = True
            if oye[1]: s = oye[1].espera(1)
            else: time.sleep(1)
            if not s: continue
        try:
            if not s:
                try: s = serial.Serial(puerto, 115200, timeout=.1, write_timeout=2, exclusive=True)
                except (OSError, serial.SerialException): MALO[:] = puerto, time.monotonic() + 15; raise
            with contextlib.closing(s):
                di("Gentlebara conectado", f"en {puerto}" if puerto else "por WiFi"); avisado = False; p = Puente(s); s.write(b"?\nD\n" + (b"K\n" if ARGS.calibrar else b"")); ARGS.calibrar = False; p.corre(consola)
        except (OSError, serial.SerialException) as e:
            if not avisado: di("sin placa:", e); avisado = True
            time.sleep(1.5 if puerto else .2)
        finally:
            if p:
                p.vivo = False
                p.boca.calla()
                if p.baja: p.musica_sube()
                if p.oido: p.oido.mata()
                p.sigue()
except KeyboardInterrupt: di("hasta luego")
