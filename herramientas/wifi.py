#!/usr/bin/env -S uv run --script
# /// script
# requires-python = ">=3.13"
# dependencies = ["pyserial"]
# ///
"""Une a Gentlebara con tu WiFi. Conecta la placa por USB y corre:  uv run herramientas/wifi.py
La contraseña va directo de tu teclado a la placa por el cable; no se guarda en la Mac ni aparece en ningún registro.
      --olvida     borra de la placa la red, la contraseña y la clave"""
import base64, getpass, subprocess, sys, time
from pathlib import Path

RAIZ = Path(__file__).resolve().parent.parent; sys.path.insert(0, str(RAIZ / "puente"))
import red
import serial
from serial.tools import list_ports

b64 = lambda s: base64.b64encode(s.encode()).decode()
ARRANQUE = str(RAIZ / "herramientas/arranque.sh")


class Placa:
    def __init__(self):
        p = next((p.device for p in list_ports.comports() if p.vid == 0x303A), None)
        if not p: raise SystemExit("No veo la placa. Conéctala por USB y vuelve a intentar.")
        try: self.s = serial.Serial(p, 115200, timeout=.1, write_timeout=3, exclusive=True)
        except (OSError, serial.SerialException): raise SystemExit("Otro programa está usando la placa. Cierra el puente o el monitor y vuelve a intentar.")
        self.b = b""

    def di(self, l): self.s.write(l.encode() + b"\n")

    def oye(self, t, cada=None):
        """Renglones "red …" que mande la placa durante t segundos."""
        fin = time.monotonic() + t; late = 0
        while time.monotonic() < fin:
            if time.monotonic() > late: late = time.monotonic() + 1; self.di("?")      # mantiene viva la conexión por cable
            self.b += self.s.read(max(1, self.s.in_waiting)); *ls, self.b = self.b.split(b"\n")
            for l in ls:
                if l.startswith(b"red "): yield l.decode(errors="replace").strip()[4:]
            if cada and cada(): return


def elige(placa):
    print("Buscando redes…"); placa.di("$busca"); redes = {}
    for l in placa.oye(20):
        t = l.split()
        if t[0] == "ve" and len(t) == 4: n = base64.b64decode(t[3]).decode(errors="replace"); redes[n] = max(redes.get(n, (-999, 0)), (int(t[1]), int(t[2])))
        elif t[0] == "lista": break
    else: raise SystemExit("La placa no contestó. ¿Tiene la versión con WiFi? Cárgala y vuelve a intentar.")
    orden = sorted(redes, key=lambda n: -redes[n][0])[:12]
    print("\nRedes que ve la placa (solo usa las de 2.4 GHz):")
    for i, n in enumerate(orden, 1): print(f"  {i:2}. {n}   {'buena' if redes[n][0] > -67 else 'regular' if redes[n][0] > -78 else 'débil'}{'' if redes[n][1] else '   ABIERTA, sin contraseña'}")
    while True:
        r = input(f"\nPASO 1 de 2. Escribe solo el NÚMERO de tu red (1 a {len(orden)}), o la letra o si está oculta: ").strip()
        if r.isdigit() and 1 <= int(r) <= len(orden): return orden[int(r) - 1]
        if r.lower() == "o" or not orden:
            r = input("Nombre de tu red oculta (NO la contraseña): ").strip()
            if r and len(r.encode()) <= 32: return r
        else: print("\x1b[1A\x1b[2K\x1b[1A\x1b[2KAhí va el número de la lista, no el nombre ni la contraseña. La contraseña la pido después.")      # borra lo escrito: pudo ser la contraseña


def une(placa):
    nombre = elige(placa); clave = getpass.getpass(f"\nPASO 2 de 2. Ahora sí, la CONTRASEÑA de «{nombre}» (no se ve al escribir): ")
    if clave and not 8 <= len(clave.encode()) <= 64: raise SystemExit("Las contraseñas de WiFi tienen entre 8 y 63 letras. No cambié nada.")
    mac = subprocess.run(["scutil", "--get", "LocalHostName"], capture_output=True, text=True).stdout.strip()
    if not mac: raise SystemExit("Tu Mac no tiene nombre de red local (Ajustes > General > Compartir).")
    casa = next((r for i in ("en0", "en1") if (r := subprocess.run(["ipconfig", "getifaddr", i], capture_output=True, text=True).stdout.strip())), "")
    c = red.crea(); oyente = red.Oyente(c, di=lambda *_: None); unida = None
    placa.di(f"$red {b64(nombre)} {b64(clave) if clave else '-'} {c['psk']} {b64(mac + '.local')} {c['puerto']} {casa}"); del clave
    def llega():
        nonlocal unida; unida = unida or oyente.espera(0); return bool(unida)
    print("Conectando…"); falla = ""; dentro = False
    for l in placa.oye(60, llega):
        t = l.split(maxsplit=2)
        if t[0] == "mal": raise SystemExit("La placa no aceptó los datos.")
        if t[0] == "estado" and t[1] == "3" and not dentro: dentro = True; s = int(t[2]); print(f"  ✓ Ya está en tu red (señal {'buena' if s > -67 else 'regular' if s > -78 else 'débil'})")
        if t[0] == "falla": falla = t[2]; break
        if t[0] == "mac" and t[1] == "0": falla = "No encuentra a tu Mac. ¿Están en la misma red? En una red de invitados los aparatos no se ven entre sí."
        if t[0] == "mac" and t[1] == "1": falla = "No logra hablar con tu Mac. Revisa que estén en la misma red (no en la de invitados) y el firewall: Ajustes > Red > Firewall."
    if not unida: raise SystemExit(f"\n  ✗ {falla or 'No logró conectarse.'}\nCorre esto otra vez para reintentar. Por cable todo sigue igual.")
    t = time.monotonic(); d = b""
    while b"~" not in d and time.monotonic() - t < 8: d += unida.read(100)
    unida.close(); oyente.close()
    if b"~" not in d: raise SystemExit("\n  ✗ Se conectó, pero no se escucharon bien. Intenta otra vez.")
    print("  ✓ Tu Mac y la placa se reconocieron, con conexión cifrada")
    print("\nListo. Desconecta el cable y ponla en un cargador: en unos segundos se conecta sola.\nEl botón WiFi de la cortina la apaga y la prende.")


def main():
    if not sys.stdin.isatty(): raise SystemExit("Corre esto en tu Terminal: te va a pedir la contraseña.")
    corria = (Path.home() / "Library/LaunchAgents/com.thecapibara.gentlebara.plist").exists()
    if corria: subprocess.run([ARRANQUE, "quitar"], stdout=subprocess.DEVNULL); time.sleep(1)
    try:
        placa = Placa()
        try:
            if "--olvida" in sys.argv: placa.di("$olvida"); bien = any(l == "olvidada" for l in placa.oye(3)); red.CONF.unlink(missing_ok=True); print("Listo: la placa olvidó tu red." if bien else "La placa no contestó; borré la clave de la Mac, así que ya no puede conectarse.")
            else: une(placa)
        finally:
            try: placa.di("$fin"); placa.s.close()
            except (OSError, serial.SerialException): pass
    except KeyboardInterrupt: print("\nCancelado.")
    finally:
        if corria: subprocess.run([ARRANQUE, "instalar"], stdout=subprocess.DEVNULL)


main()
