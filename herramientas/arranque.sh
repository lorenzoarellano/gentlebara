#!/bin/sh
# Arranque automático del puente: se abre al iniciar sesión y vuelve solo si falla.
# Uso: herramientas/arranque.sh instalar | quitar | reiniciar | estado
set -eu
N=com.thecapibara.gentlebara; P="$HOME/Library/LaunchAgents/$N.plist"; YO="gui/$(id -u)"; D="$HOME/Library/Logs/Gentlebara"
R=$(cd "$(dirname "$0")/.." && pwd)
vivo() { launchctl print "$YO/$N" >/dev/null 2>&1; }
apaga() { vivo || return 0; launchctl bootout "$YO/$N" 2>/dev/null || true; i=0; while vivo && [ $i -lt 50 ]; do sleep .2; i=$((i + 1)); done; }
case "${1:-estado}" in
instalar)
  UV=$(command -v uv) || { echo "Falta uv: https://docs.astral.sh/uv/"; exit 1; }
  mkdir -p "$HOME/Library/LaunchAgents" "$D"; apaga
  # la música busca gentle-shell y node en el PATH; launchd no hereda el de tu Terminal
  /usr/bin/python3 - "$P" "$N" "$UV" "$R" "$D" "$(dirname "$UV"):$HOME/.local/bin:/opt/homebrew/bin:/usr/local/bin:/usr/bin:/bin:/usr/sbin:/sbin" <<'PY'
import plistlib, sys
p, n, uv, r, d, ruta = sys.argv[1:]
plistlib.dump({"Label": n, "ProgramArguments": [uv, "run", "--quiet", "--script", r + "/puente/gentlebara.py", "--diario", d + "/puente.log"],
  "WorkingDirectory": r, "RunAtLoad": True, "KeepAlive": True, "ThrottleInterval": 10, "ProcessType": "Interactive", "ExitTimeOut": 8,
  "EnvironmentVariables": {"PATH": ruta, "PYTHONDONTWRITEBYTECODE": "1"}, "StandardOutPath": "/dev/null", "StandardErrorPath": d + "/fallas.log"}, open(p, "wb"))
PY
  launchctl enable "$YO/$N"; launchctl bootstrap "$YO" "$P"; echo "Listo: el puente ya corre y se abrirá solo al iniciar sesión." ;;
quitar) apaga; rm -f "$P"; echo "Quitado. Para abrirlo a mano: uv run puente/gentlebara.py" ;;
reiniciar) vivo || { echo "No está instalado"; exit 1; }; launchctl kickstart -k "$YO/$N"; echo "Reiniciado." ;;
estado)
  if vivo; then launchctl print "$YO/$N" | grep -E "^	(state|pid|runs|last exit code) =" || true; echo "Registro: $D/puente.log"; tail -n 8 "$D/puente.log" 2>/dev/null || true
  else echo "Sin arranque automático."; fi ;;
*) echo "Uso: $0 instalar | quitar | reiniciar | estado"; exit 1 ;;
esac
