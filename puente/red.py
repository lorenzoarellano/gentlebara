"""El lado de la Mac del WiFi: espera a que la placa llame. TLS con clave compartida (PSK): sin la clave, no hay conexión."""
import ipaddress, json, os, secrets, select, socket, ssl, threading, time
from pathlib import Path

CONF = Path(__file__).resolve().parent.parent / "datos/red.json"      # clave y puerto; solo la puede leer tu usuario, y git no la ve
CIFRAS = "ECDHE-PSK-AES256-CBC-SHA384:ECDHE-PSK-AES128-CBC-SHA256"     # llave nueva en cada conexión
PUERTO = 47815


def lee():
    try: c = json.loads(CONF.read_text()); return c if len(bytes.fromhex(c["psk"])) == 32 and 1023 < int(c["puerto"]) < 65536 else None
    except (OSError, ValueError, KeyError, TypeError): return None


def crea():
    """Clave nueva: la anterior deja de servir."""
    c = {"psk": secrets.token_hex(32), "puerto": PUERTO}; CONF.parent.mkdir(exist_ok=True); t = CONF.with_suffix(".nuevo"); t.unlink(missing_ok=True)
    with os.fdopen(os.open(t, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600), "w") as f: json.dump(c, f)
    t.replace(CONF); return c


class Cable:
    """Una conexión ya comprobada, con la misma forma que el puerto USB: read, write, in_waiting, close."""
    in_waiting = 4096

    def __init__(self, s): self.s, self.lk, self.ultimo = s, threading.Lock(), time.monotonic(); s.setblocking(False)

    def read(self, n):
        with self.lk: listo = self.s.pending()
        if not listo and not select.select([self.s], [], [], .1)[0]: return b""
        with self.lk:
            try: d = self.s.recv(n)
            except (ssl.SSLWantReadError, ssl.SSLWantWriteError): return b""
        if not d: raise OSError("la placa colgó")
        self.ultimo = time.monotonic(); return d

    def write(self, d):
        d = memoryview(d); fin = time.monotonic() + 4
        while d:
            lee_ = False
            with self.lk:                                # se suelta entre intentos: leer y escribir no se estorban
                try: d = d[self.s.send(d):]; continue
                except ssl.SSLWantReadError: lee_ = True
                except ssl.SSLWantWriteError: pass
            if time.monotonic() > fin: raise OSError("la placa dejó de recibir")
            select.select([self.s] if lee_ else [], [] if lee_ else [self.s], [], .2)

    def close(self):
        try: self.s.close()
        except OSError: pass


class Oyente:
    def __init__(self, conf, di=print, host="0.0.0.0"):
        self.di, self.queja = di, 0; k = bytes.fromhex(conf["psk"])
        c = self.ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER); c.minimum_version = c.maximum_version = ssl.TLSVersion.TLSv1_2; c.set_ciphers(CIFRAS)
        c.set_psk_server_callback(lambda quien: k if quien == "gentlebara" else b"", None)
        self.l = socket.socket(); self.l.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1); self.l.bind((host, int(conf["puerto"]))); self.l.listen(2); self.puerto = self.l.getsockname()[1]

    def espera(self, t):
        """La siguiente placa que pruebe tener la clave, o None."""
        if not select.select([self.l], [], [], t)[0]: return None
        s, de = self.l.accept()
        try:
            if not ipaddress.ip_address(de[0]).is_private: raise OSError("no viene de tu red")
            s.settimeout(5); s.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1); return Cable(self.ctx.wrap_socket(s, server_side=True))
        except (OSError, ValueError) as e:               # ssl.SSLError es OSError
            s.close()
            if time.monotonic() > self.queja: self.queja = time.monotonic() + 60; self.di("rechacé una conexión sin la clave:", type(e).__name__)
            return None

    def close(self): self.l.close()
