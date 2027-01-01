"""La manada y el consumo: lee los agentes de Gentle Shell y les entrega mensajes.

Usa el relevo local de gentle-shell-server (`stdio`), el mismo canal que usa la app. No arranca el
servidor, no abre conversaciones y solo escribe a un agente cuando se lo pides desde el walkie-talkie.
"""
import datetime, hashlib, json, os, queue, subprocess, threading, time
from pathlib import Path

SERVIDOR = os.environ.get("GENTLE_SERVER") or "/Applications/Gentle Shell.app/Contents/MacOS/gentle-shell-server"
SESIONES = Path(os.environ.get("GENTLE_SESSIONS") or Path.home() / ".gentle-shell/agent/sessions")
LISTA, TRABAJA, NECESITA, TERMINO, FALLO, DUERME = "ltnfxd"      # mismo orden que ESTADOS en agentes.h
CRIA = {"running": TRABAJA, "waiting": NECESITA, "finished": TERMINO, "failed": FALLO, "stopped": LISTA}
ESPERA_ENVIO = 4                                                 # segundos para arrepentirse


def hace(seg):
    m = int(seg // 60)
    return "un momento" if m < 1 else f"{m} min" if m < 60 else f"{m // 60} h" if m < 1440 else f"{m // 1440} d"


def plano(s): return " ".join(str(s or "").split())


class Manada:
    """Mantiene la lista de agentes al día en su propio hilo. `avisos` son líneas (estado, texto) para el walkie-talkie."""
    def __init__(self, di):
        self.di, self.agentes, self.vivo = di, None, False
        self.p, self.cerrojo, self.avisos = None, threading.Lock(), queue.Queue()
        self.vistos, self.crias, self.charla, self.plan, self.pregunta, self.prox = {}, {}, None, None, None, 0; self.contestada = None; self.dijo = ""; self.oido = self.latido = 0
        threading.Thread(target=self._corre, daemon=True).start()
        threading.Thread(target=self._cuida, daemon=True).start()

    def _di(self, **k):
        with self.cerrojo:
            try: self.p.stdin.write((json.dumps(k) + "\n").encode()); self.p.stdin.flush(); return True
            except (OSError, AttributeError, ValueError): return False

    def _corre(self):
        while True:
            try:                                                 # `list` falla si no hay servidor y nunca lo arranca
                if subprocess.run([SERVIDOR, "list", "--json"], capture_output=True, timeout=10).returncode == 0: self._sigue()
            except (OSError, subprocess.TimeoutExpired): pass
            except Exception as e: self.di("manada:", type(e).__name__, e)      # un dato raro no la deja muerta
            self.vivo, self.pregunta = False, None
            if self.charla and self.charla["paso"] != "pausa": self._fin("E", "Se cortó con Gentle Shell")
            if time.monotonic() - self.oido > 6: self.agentes = None      # un corte breve no borra la manada
            time.sleep(1 if self.agentes is not None else 4)

    def _sigue(self):
        self.p = subprocess.Popen([SERVIDOR, "stdio"], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
        try:
            self._di(type="hello", version=1)
            for l in self.p.stdout:
                self.oido = time.monotonic()
                if not l.strip(): continue
                try: m = json.loads(l)
                except ValueError: continue
                t = m.get("type")
                if t == "hello":
                    if m.get("version") != 1: return self.di("manada: esta versión de Gentle Shell habla otro protocolo")
                    self.vivo = True; self._di(type="list")
                elif t == "refused": return
                elif t == "sessions": self.agentes = [s for s in m.get("sessions", []) if not s.get("closed")]
                else: self._respuesta(m); self._charla(m); self._plan(m)
        finally:
            self.p.kill(); self.p.wait()

    # ---- lo que ve la placa
    def lista(self):
        """[(id, estado, crías, nombre, línea, detalle)] o None sin Gentle Shell."""
        if self.agentes is None: return None
        ahora, out = time.time(), []
        for s in self.agentes[:8]:
            i, e, hace_ = s["id"], s.get("state"), ahora - s.get("since", ahora * 1000) / 1000
            v = self.vistos.setdefault(i, {"trabajo": False})
            if e == "working": v["trabajo"] = True
            carpeta = Path(s.get("cwd") or "").name; det = carpeta and "en " + carpeta
            q = s.get("question") or {}
            if e == "waiting": est, lin, det = NECESITA, "Te necesita · toca aquí", plano(q.get("title")) + (" " + plano(q["message"]) if q.get("message") else "") or "Tiene una pregunta"
            elif e == "error": est, lin, det = FALLO, "Algo falló", plano(s.get("error")) or det
            elif e == "working": est, lin = TRABAJA, "Trabaja hace " + hace(hace_)
            elif not s.get("hibernated") and v["trabajo"] and hace_ < 180: est, lin = TERMINO, "¡Terminó!"
            elif not s.get("hibernated") and hace_ < 900: est, lin = LISTA, "Lista para ti"
            else: est, lin = DUERME, "Descansa hace " + hace(hace_)
            cr = ""
            for c in (s.get("subagents") or {}).get("shown", []):  # las que ya acabaron se quedan un minuto y se van
                k, ce = c.get("id"), CRIA.get(c.get("state"), LISTA); a = self.crias.get(k)
                if not a or a[0] != ce: a = self.crias[k] = (ce, ahora if a else 0)
                if ce in (TRABAJA, NECESITA) or ahora - a[1] < 60: cr += ce
                if ce == TRABAJA and est == TRABAJA and c.get("task") and len(cr) == 1: det = plano(c["task"])
            out.append((i, est, cr[:3] or "-", plano(s.get("title")) or carpeta or "Sin nombre", lin, det or ""))
        return out

    def nombre(self, i): return next((plano(s.get("title")) for s in self.agentes or [] if s["id"] == i), "")

    # ---- preguntas
    def cuestion(self, i):
        """(clave, botones, opciones, texto) de la pregunta abierta de ese agente, o None. La clave cambia si cambia una letra."""
        s = next((s for s in self.agentes or [] if s["id"] == i), None); q = (s or {}).get("question")
        if not q or s.get("state") != "waiting" or not q.get("id"): return None
        op = ["Sí", "No"] if q.get("method") == "confirm" else [o for o in q.get("options") or []] if q.get("method") == "select" else []
        renglon = lambda t: "\1".join(" ".join(l.split()) for l in str(t or "").strip().splitlines())
        texto = "\1".join(t for t in (renglon(q.get("title")), renglon(q.get("message"))) if t); vis = [renglon(o) for o in op]
        cabe = not q.get("cut") and 0 < len(op) <= 12 and len(texto.encode()) < 2900 and all(isinstance(o, str) and o and len(v.encode()) < 400 for o, v in zip(op, vis))
        return hashlib.sha256(json.dumps([i, q], sort_keys=True).encode()).hexdigest()[:10], cabe, vis if cabe else [], texto

    def contesta(self, i, clave, n):
        """Manda la opción n, solo si la pregunta sigue siendo exactamente la que se leyó en la placa."""
        s = next((s for s in self.agentes or [] if s["id"] == i), None); c = self.cuestion(i)
        if not c or c[0] != clave or not c[1] or not 0 <= n < len(c[2]): return False
        q = s["question"]; r = {"confirmed": n == 0} if q["method"] == "confirm" else {"value": q["options"][n]}
        self.contestada = [i, clave, q["id"], ""]
        return self._di(type="answer", session=i, id=q["id"], **r)

    def _respuesta(self, m):
        c = self.contestada
        if c and m.get("type") == "error" and m.get("id") == c[2]: c[3] = "no"

    def quedo(self):
        """True si la respuesta entró, False si la rechazaron, None si aún no se sabe."""
        c = self.contestada
        if not c: return None
        if c[3]: self.contestada = None; return False
        a = self.cuestion(c[0])
        if self.agentes is not None and (not a or a[0] != c[1]): self.contestada = None; return True

    # ---- walkie-talkie
    def puede(self, i):
        s = next((s for s in self.agentes or [] if s["id"] == i), None)
        if not s: return "Ese agente ya no está abierto"
        if s.get("state") == "waiting": return "Primero contesta su pregunta en La manada"
        if s.get("state") == "error": return "Ese agente se detuvo por un error"
        if self.charla: return "Aún espero la respuesta anterior"

    def envia(self, i, texto):
        """Espera unos segundos por si te arrepientes y luego entrega el mensaje."""
        self.charla = {"id": i, "texto": texto, "sale": time.monotonic() + ESPERA_ENVIO, "paso": "pausa", "dijo": ""}

    def anula(self):
        if self.charla and self.charla["paso"] == "pausa": self.charla = None; return True
        return False

    def _fin(self, est, texto):
        c, self.charla = self.charla, None
        if c and c["paso"] != "pausa": self._di(type="detach", session=c["id"])
        self.avisos.put((est, texto))

    def _cuida(self):
        while True:
            try: self._vuelta()
            except Exception as e: self.di("manada:", type(e).__name__, e); time.sleep(1)

    def _vuelta(self):
        time.sleep(.1); c, t = self.charla, time.monotonic()
        if self.vivo and t - self.latido > 10:               # señal de vida: a los 45 s de silencio el servidor cuelga
            self.latido = t
            with self.cerrojo:
                try: self.p.stdin.write(b"\n"); self.p.stdin.flush()
                except (OSError, AttributeError, ValueError): pass
        if c and c["paso"] == "pausa" and t > c["sale"]:
            c["paso"], c["sale"] = "entra", t + 30
            if not self._di(type="attach", session=c["id"]): self._fin("E", "No hay conexión con Gentle Shell")
        elif c and c["paso"] in ("entra", "manda") and t > c["sale"]: self._fin("E", "El agente no contestó, revisa la app")
        elif c and c["paso"] == "espera" and t > c["sale"]: self.dijo = ""; self._fin("3", "Sigue trabajando. Míralo en la app")
        if self.pregunta and t > self.pregunta[1]: self._suelta()
        if self.vivo and not c and not self.pregunta and t > self.prox:      # límites del plan: cada 5 minutos
            # solo con uso reciente (o la primera vez): conectarse a uno inactivo no lo dejaría dormir
            util = lambda s: s.get("state") == "working" or (s.get("state") == "idle" and (not self.plan or time.time() - s.get("since", 0) / 1000 < 600))
            libre = next((s["id"] for s in self.agentes or [] if not s.get("hibernated") and util(s)), None)
            self.prox = t + (300 if libre else 15)
            if libre: self.pregunta = (libre, t + 25); self._di(type="attach", session=libre)

    def _charla(self, m):
        c = self.charla
        if not c or m.get("session") != c["id"] or c["paso"] == "pausa": return
        r, t = m.get("record") or {}, m.get("type")
        if t == "snapshot" and c["paso"] == "entra":
            c["paso"] = "manda"                                  # "steer": si está trabajando, lo lee en su siguiente paso
            self._di(type="request", session=c["id"], id="voz", command={"type": "prompt", "message": c["texto"], "streamingBehavior": "steer"})
        elif t == "response" and m.get("id") == "voz":
            if not r.get("success"): return self._fin("E", "No pude entregar el mensaje")
            c["paso"], c["sale"] = "espera", time.monotonic() + 900; self.avisos.put(("2", c["texto"]))
        elif t == "event" and r.get("type") == "message_end" and (r.get("message") or {}).get("role") == "assistant":
            x = r["message"].get("content")
            d = x if isinstance(x, str) else " ".join(p.get("text", "") for p in x or [] if p.get("type") == "text")
            if d.strip(): c["dijo"] = d
        elif t == "event" and r.get("type") == "agent_settled" and c["paso"] == "espera": self.dijo = c["dijo"]; self._fin("3", plano(c["dijo"].replace("*", "").replace("`", "")) or "Listo")
        elif t in ("detached", "error"): self._fin("E", "Se cerró ese agente" if t == "detached" else "No pude entregar el mensaje")

    # ---- límites de la suscripción
    def _suelta(self):
        s, self.pregunta = self.pregunta[0], None
        if not (self.charla and self.charla["id"] == s): self._di(type="detach", session=s)

    def _plan(self, m):
        if not self.pregunta or m.get("session") != self.pregunta[0]: return
        pide = lambda i, me: self._di(type="desktop", session=self.pregunta[0], id=i, payload=json.dumps(
            {"schema": "gentle-shell.desktop-rpc/v1", "requestId": i, "method": me, "params": {}}))
        if m["type"] == "snapshot": pide("plan", "get_subscription_usage")
        elif m["type"] in ("detached", "error"): self.pregunta = None
        r = m.get("record") or {}
        if r.get("method") != "setWidget" or not r.get("widgetLines"): return
        try: w = json.loads(r["widgetLines"][0])
        except (ValueError, TypeError): return
        if not isinstance(w, dict) or w.get("requestId") not in ("plan", "plan2"): return
        if w.get("ok"):
            con = [p for p in w["data"].get("providers", []) if p.get("limits")]
            if con: self.plan = con
            if w["requestId"] == "plan" and any(p.get("status") == "stale" for p in con): return pide("plan2", "refresh_subscription_usage")
        self._suelta()


class Consumo:
    """Suma tokens y costo de los registros de Gentle Shell. Lee solo números, nunca el texto de las conversaciones."""
    def __init__(self, cache):
        self.cache, self.pos, self.suma = cache, {}, {}           # suma[(día, proveedor)] = [tokens, costo, respuestas]
        try: self.plan = json.loads(cache.read_text())
        except (OSError, ValueError): self.plan = []

    def lee(self):
        hoy = datetime.date.today()
        for f in SESIONES.glob("**/*.jsonl"):
            try:
                n = f.stat().st_size; p = self.pos.get(f, 0)
                if n <= p: continue
                with f.open("rb") as h:
                    h.seek(p)
                    for l in h:
                        if not l.endswith(b"\n"): break           # aún la están escribiendo
                        p += len(l)
                        if b'"usage"' in l: self._suma(l)
                self.pos[f] = p
            except OSError: continue
        return hoy

    def _suma(self, l):
        try:
            e = json.loads(l); m = e["message"]; u = m["usage"]
            if e["type"] != "message" or m["role"] != "assistant": return
            dia = datetime.datetime.fromisoformat(e["timestamp"].replace("Z", "+00:00")).astimezone().date()
            tok = u.get("totalTokens") or sum(u.get(k) or 0 for k in ("input", "output", "cacheRead", "cacheWrite"))
            s = self.suma.setdefault((dia, m.get("provider") or "?"), [0, 0, 0]); s[0] += tok; s[1] += (u.get("cost") or {}).get("total") or 0; s[2] += 1
        except (ValueError, KeyError, TypeError, AttributeError): return

    def lineas(self, plan):
        """Líneas listas para la placa."""
        hoy = self.lee()
        if plan and plan != self.plan:
            self.plan = plan
            try: self.cache.parent.mkdir(exist_ok=True); self.cache.write_text(json.dumps(plan))
            except OSError: pass
        nom = {p["provider"]: p.get("plan") or "" for p in self.plan}; out = []
        dia = lambda n: hoy - datetime.timedelta(days=n)
        corto = lambda n: f"{n / 1e6:.1f} M" if n >= 1e6 else f"{n / 1e3:.0f} k" if n >= 1e3 else str(n)
        for k, dias in enumerate((1, 7, 30)):
            x = [(pr, v) for (d, pr), v in self.suma.items() if dia(dias - 1) <= d <= hoy]
            tok, usd = sum(v[0] for _, v in x), sum(v[1] for _, v in x); fuera = sum(v[1] for pr, v in x if pr not in nom)
            pl = next((p for p in nom.values() if p), "")
            out.append(f"U {k} ${usd:.2f}\t{corto(tok)} tokens\t" + ("Sin uso todavía" if not tok else f"${fuera:.2f} fuera de tu plan" + (" " + pl.capitalize() if pl else "") if nom else "Costo estimado"))
        for k, dias in enumerate((7, 30)):
            v = [sum(s[1] for (d, _), s in self.suma.items() if d == dia(n)) for n in range(dias - 1, -1, -1)]; mx = max(v) or 1
            out.append(f"V {k} " + "".join("%02x" % round(a / mx * 255) for a in v) + (" " + "".join("LMMJVSD"[dia(n).weekday()] for n in range(6, -1, -1)) if k == 0 else ""))
        v = [w for p in self.plan for l in p.get("limits", [])[:1] for w in l.get("windows", [])][:2]
        for k, w in enumerate(v):
            r = (w.get("resetAt") or 0) / 1000; n = {"5h": "5 horas", "week": "Semana", "weekly": "Semana"}.get(w.get("label"), plano(w.get("label")))
            cuando = datetime.datetime.fromtimestamp(r)
            cad = time.time() > r > 0
            out.append(f"W {k} {-1 if cad else round(w.get('usedPercent') or 0)} {n}\t" + ("se renovó" if cad else "" if not r else cuando.strftime("hasta %H:%M") if cuando.date() == hoy else f"hasta {cuando.day}/{cuando.month}"))
        out.append(f"W {len(v)}")                                 # cuántas hay
        return out
