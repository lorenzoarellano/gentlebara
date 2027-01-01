# /// script
# requires-python = ">=3.11"
# dependencies = ["pyserial"]
# ///
"""Oye a Gentlebara en la bocina de la placa, conectada por cable.

    uv run herramientas/oir_voz.py
    uv run herramientas/oir_voz.py "Lo que quieras que diga" --volumen 60

Detiene un momento el puente, porque solo uno puede usar el cable, y lo vuelve a abrir al terminar."""
import argparse, array, glob, subprocess, sys, time
from pathlib import Path
import serial
R = Path(__file__).resolve().parent.parent; sys.path.insert(0, str(R / "puente")); sys.dont_write_bytecode = True
import voz

a = argparse.ArgumentParser(); a.add_argument("texto", nargs="?", default="¡Hola! Soy Gentlebara. Ya puedo hablar. ¿Cómo me oigo?"); a.add_argument("--volumen", type=int, default=100); a = a.parse_args()
audio = array.array("h", (int(v * max(0, min(100, a.volumen)) / 100) for v in array.array("h", voz.crea(a.texto[:400]))))
arranque = str(R / "herramientas/arranque.sh"); habia = "Sin arranque" not in subprocess.run([arranque, "estado"], capture_output=True, text=True).stdout
if habia: subprocess.run([arranque, "quitar"], capture_output=True, check=True); time.sleep(1)
try:
    p = glob.glob("/dev/cu.usbmodem*")
    if not p: sys.exit("No veo la placa: conéctala con el cable.")
    with serial.Serial(p[0], 115200, timeout=.1, write_timeout=2) as s:
        time.sleep(.5); s.write(b"RI\n"); t = time.monotonic()
        for i, l in enumerate(voz.pedazos(audio.tobytes())):
            s.write((l + "\n").encode()); time.sleep(max(0, t + i * .04 / 1.15 - .4 - time.monotonic()))
        s.write(b"RF\n"); fin, b = time.monotonic() + len(audio) / 16000 + 2, b""
        while time.monotonic() < fin and b"voz lista" not in b: b += s.read(4096)
        print("Listo." if b"voz lista" in b else "La placa no avisó que terminó. ¿Tiene el programa nuevo y el botón Voz prendido?")
finally:
    if habia: subprocess.run([arranque, "instalar"], capture_output=True, check=True)
