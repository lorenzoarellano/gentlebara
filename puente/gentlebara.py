#!/usr/bin/env -S uv run --script
# /// script
# requires-python = ">=3.11"
# dependencies = ["pyserial"]
# ///
"""Puente de Gentlebara: une la placa (USB) con gentle-stream y el dictado local de macOS.

Uso:  uv run puente/gentlebara.py            (Ctrl+C para cerrar)
      --puerto /dev/cu.usbmodemXXXX          si hay más de una placa
      --calibrar                             vuelve a ajustar el toque
      --consola                              acepta órdenes de prueba: "foto a.png", "Z x y [x2] [ms] [y2]"
"""
import argparse, base64, json, os, queue, struct, subprocess, sys, threading, time, zlib
from multiprocessing.connection import Client
from pathlib import Path

import serial
from serial.tools import list_ports

AQUI = Path(__file__).resolve().parent
BIN = os.environ.get("GENTLE_STREAM") or str(Path.home() / "Library/Application Support/gentle-shell-gpui/toolchain/music/bin/gentle-stream")
CORRE = (Path(os.environ["XDG_RUNTIME_DIR"]) / "gentle-stream" if os.environ.get("XDG_RUNTIME_DIR")
         else Path(os.environ.get("XDG_CACHE_HOME") or Path.home() / ".cache") / "gentle-stream" / "run")
BARRAS = 20
HISTORIAL = AQUI.parent / "datos/canciones.json"   # estilos completos: volver a ponerlos no gasta tokens
di = lambda *a: print(time.strftime("%H:%M:%S"), *a, flush=True)


def ctl(*a, espera=20):
    """Orden pública de gentle-stream; devuelve su JSON."""
    try:
        r = subprocess.run([BIN, "ctl", *a, "--json"], capture_output=True, text=True, timeout=espera)
        return json.loads((r.stdout.strip() or r.stderr.strip()).splitlines()[-1])
    except (OSError, subprocess.TimeoutExpired, ValueError, IndexError) as e:
        return {"ok": False, "error": type(e).__name__}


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
        self.vol = None; self.titulo = None; self.fin = queue.Queue(); self.fotos = {}; self.foto = None; self.vivo = True; self.ya = False; self.can = Canciones(); self.estilo = None; self.listar = True
        threading.Thread(target=self._lee, daemon=True).start()

    def manda(self, l): self.s.write((l + "\n").encode())

    def _lee(self):
        b = b""
        try:
            while self.vivo:
                b += self.s.read(max(1, self.s.in_waiting))
                *ls, b = b.split(b"\n")
                for l in ls: self.cola.put(l.strip())
        except (OSError, serial.SerialException, TypeError): self.cola.put(None)

    # ---- órdenes que llegan de la placa
    def atiende(self, l):
        if l is None: raise serial.SerialException("se desconectó la placa")
        if l.startswith(b"A "):
            if self.oido and self.oyendo:
                try: self.oido.voz.put(base64.b64decode(l[2:], validate=True))
                except ValueError: pass
            return
        if l.startswith(b"I "): return self._foto(l)
        o = l.decode(errors="replace")
        if o.startswith("vol "): self.vol = int(o[4:]); return
        if o.startswith(("fps", "hola")):
            if ARGS.consola: di("placa:", o)
            return
        di("placa:", o)
        if o.startswith(("toque", "calibra")): return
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
            self.oyendo, self.enviar = True, False
        elif o == "cancel":
            if self.oido: self.oido.mata()
            self.oido = None; self.oyendo = self.enviar = False; self.sigue()
        elif o == "send" and self.oido:
            self.calla(); self.enviar = True

    def sigue(self):
        if self.pausada: self.m.pide("play"); self.pausada = False

    def calla(self):
        if self.oyendo: self.oyendo = False; self.manda("F"); self.oido.cierra()

    def dictado(self):
        o = self.oido
        if not o: return
        if o.nuevo: o.nuevo = False; self.manda("H " + corta(o.texto, 240))
        t = time.monotonic()
        if self.oyendo and ((o.texto and t - o.cambio > 1.8) or (not o.texto and t - o.ini > 9) or t - o.ini > 25 or o.final): self.calla()
        if self.enviar and (o.final or t - o.cambio > 6 and t - o.ini > 6):
            self.oido, self.enviar = None, False
            texto = " ".join(o.texto.split())[:200]
            if not texto: self.sigue(); return self.manda("E No te oí, intenta otra vez")
            di("pidiendo música:", texto); self.manda("C " + corta(texto, 240)); self.sigue()
            threading.Thread(target=lambda: self.fin.put(ctl("mood", texto, espera=150)), daemon=True).start()

    # ---- foto de la pantalla en PNG
    def _foto(self, l):
        try: _, y, d = l.split(b" ", 2); d = base64.b64decode(d, validate=True); self.fotos[int(y)] = d
        except ValueError: return
        if int(y) != 447 or not self.foto: return
        crudo = b""
        for y in range(448):
            crudo += b"\0"
            for (p,) in struct.iter_unpack(">H", self.fotos.get(y, bytes(736))):
                crudo += bytes(((p >> 11) * 255 // 31, (p >> 5 & 63) * 255 // 63, (p & 31) * 255 // 31))
        t = lambda k, d: struct.pack(">I", len(d)) + k + d + struct.pack(">I", zlib.crc32(k + d))
        Path(self.foto).write_bytes(b"\x89PNG\r\n\x1a\n" + t(b"IHDR", struct.pack(">IIBBBBB", 368, 448, 8, 2, 0, 0, 0)) + t(b"IDAT", zlib.compress(crudo)) + t(b"IEND", b""))
        di("foto", self.foto, len(self.fotos), "filas"); self.fotos, self.foto = {}, None

    def nota(self, e):
        """Recuerda el estilo que suena y le manda la lista a la placa cuando cambia."""
        if self.can.anota(e): self.listar = True
        if e != self.estilo: self.estilo = e; self.listar = True
        if not self.listar: return
        self.listar = False; self.manda("N")
        for i, x in enumerate(self.can.l):
            self.manda(f"L {i} {int(self.can.clave(x) == self.can.clave(e))} {corta(x['name'], 78)}\t{corta(x['genre'], 30)} · {round(x['bpm'])} bpm")

    def corre(self, consola):
        prox = tit = 0
        while True:
            t = time.monotonic()
            try:
                while True: self.atiende(self.cola.get(timeout=max(.001, min(.02, prox - t))))
            except queue.Empty: pass
            while consola and not consola.empty():
                l = consola.get()
                if l.startswith("foto "): self.foto = l[5:].strip(); self.manda("P")
                else: self.manda(l)
            self.dictado()
            while not self.fin.empty():
                r = self.fin.get(); di("respuesta:", json.dumps(r, ensure_ascii=False)[:200])
                if r.get("ok"): self.m.pide("play"); self.manda("D")
                else: self.manda("E No pude crear esa música")
            if self.vol is not None: v, self.vol = self.vol, None; self.m.pide("set_volume", volume=v / 100)
            t = time.monotonic()
            if t < prox and not self.ya: continue
            self.ya = False
            e = self.m.pide("state", bands=BARRAS)
            if e:
                est = e["now"]["style"]; self.nota(e["style"]); toca = e["playing"]
                esp = "".join("%02x" % int(max(0, min(1, x)) * 255) for x in (e.get("spectrum") or [0] * BARRAS))
                self.manda(f"S {int(toca)} {round(e['volume'] * 100)} {round(est['bpm'])} {esp}")
                titulo = f"T {corta(est['name'], 120)}\t{corta(est['genre'], 60)} · {round(est['bpm'])} bpm"
            else:
                toca = False; self.manda("S 0 0 90 " + "00" * BARRAS); titulo = "T Gentlebara\ttoca para empezar"
            if titulo != self.titulo or t - tit > 2: self.manda(titulo); self.titulo, tit = titulo, t
            prox = t + (1 / 30 if toca else .2)


def busca(fijo):
    return fijo or next((p.device for p in list_ports.comports() if p.vid == 0x303A), None)


ap = argparse.ArgumentParser(description="Puente de Gentlebara"); ap.add_argument("--puerto"); ap.add_argument("--consola", action="store_true"); ap.add_argument("--calibrar", action="store_true")
ARGS = ap.parse_args()
consola = None
if ARGS.consola:
    consola = queue.Queue(); threading.Thread(target=lambda: [consola.put(l.rstrip("\n")) for l in sys.stdin], daemon=True).start()
if not (AQUI / "oido").exists():
    di("compilando el oído (solo la primera vez)…")
    r = subprocess.run(["swiftc", "-O", "-parse-as-library", str(AQUI / "oido.swift"), "-o", str(AQUI / "oido")], capture_output=True, text=True)
    if r.returncode: di("sin dictado: hace falta Xcode y macOS 26\n" + r.stderr[-400:])
avisado = False
try:
    while True:
        puerto = busca(ARGS.puerto); p = None
        if not puerto:
            if not avisado: di("conecta la placa por USB…"); avisado = True
            time.sleep(1); continue
        try:
            with serial.Serial(puerto, 115200, timeout=.1, write_timeout=2, exclusive=True) as s:
                di("Gentlebara conectado en", puerto); avisado = False; p = Puente(s); s.write(b"?\n" + (b"K\n" if ARGS.calibrar else b"")); ARGS.calibrar = False; p.corre(consola)
        except (OSError, serial.SerialException) as e:
            if not avisado: di("sin placa:", e); avisado = True
            time.sleep(1.5)
        finally:
            if p:
                p.vivo = False
                if p.oido: p.oido.mata()
                p.sigue()
except KeyboardInterrupt: di("hasta luego")
