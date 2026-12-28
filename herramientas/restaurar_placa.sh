#!/bin/bash
# Regresa la placa a como venía, con el respaldo local de 16 MB. BORRA Gentlebara de la placa.
set -e
cd "$(dirname "$0")/.."
F=respaldo/gentlebara-placa-original-16MB.bin
P=${1:-$(ls /dev/cu.usbmodem* 2>/dev/null | head -1)}
[ -f "$F" ] && [ -n "$P" ] || { echo "Falta el respaldo o la placa no está conectada"; exit 1; }
read -r -p "Voy a restaurar $P con el programa original. ¿Continuar? (si/no) " r; [ "$r" = si ] || exit 0
uvx esptool --chip esp32s3 --port "$P" --baud 921600 write-flash 0 "$F"
