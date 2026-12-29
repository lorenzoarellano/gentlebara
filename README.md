# Gentlebara

Una capibara de escritorio que controla la música de tu Mac, cuida a tus agentes de Gentle Shell y cuenta tus tokens. Vive en una
[Waveshare ESP32-S3-Touch-AMOLED-1.8 **V2**](https://github.com/waveshareteam/ESP32-S3-Touch-AMOLED-1.8)
y maneja [gentle-stream](https://github.com/Gentleman-Programming), el reproductor de Gentle Shell.

> Proyecto independiente, no oficial, compatible con Gentle Shell.

## Usarlo

1. Conecta la placa por USB.
2. En la Mac, una sola vez: `herramientas/arranque.sh instalar`. El puente se abre al iniciar sesión y vuelve solo si falla.

`arranque.sh estado` muestra cómo va, `reiniciar` lo reabre (úsalo tras cambiar el código) y `quitar` lo desinstala.
Si mueves la carpeta del proyecto, instálalo otra vez. Para cargar un programa a la placa o calibrarla, quítalo primero, porque ocupa el puerto.
El registro está en `~/Library/Logs/Gentlebara` y no guarda lo que dictas. Para abrirlo a mano: `uv run puente/gentlebara.py`.

| En la pantalla | Qué hace |
|---|---|
| Botón central | Reproduce o pausa. En pausa, la capibara se duerme |
| Deslizar hacia arriba o abajo | Sube o baja el volumen |
| Deslizar de derecha a izquierda | Abre "Tus canciones"; toca una para ponerla (no gasta tokens) |
| Deslizar de izquierda a derecha en la lista | Regresa al reproductor |
| Micrófono | Dicta qué música quieres; ✓ la crea, ✕ cancela |

Mientras dictas, la música se pausa sola. La voz se transcribe **en tu Mac**, sin internet.
Al tocar ✓, el texto va al modelo que tengas configurado en Gentle Shell y **gasta tokens**.

Requisitos: macOS 26, Xcode (compila el oído la primera vez), [uv](https://docs.astral.sh/uv/) y gentle-stream.

## Cómo está hecho

    placa (toques, voz)  --USB-->  puente (Python)  -->  gentle-stream
    placa (dibujo)       <--USB--  estado y espectro <--

- `placa/` programa del ESP32-S3. Cargar: `cd placa && pio run -t upload`
- `puente/gentlebara.py` une todo; `puente/oido.swift` transcribe
- `arte/` logo, poses y letra; `herramientas/hacer_arte.py` los convierte en `placa/src/arte.bin`
- `maqueta/` el diseño original (sus imágenes viven en el artifact)
- `respaldo/` copia de fábrica de la placa: **solo local, nunca se sube** (puede traer contraseñas de Wi-Fi)

Mensajes por USB, uno por línea. A la placa: `S` estado y espectro, `T` título, `H` texto oído, `F` fin de voz,
`C` componiendo, `D` listo, `E` error; de prueba: `P` captura, `Z x y [x2]` toque simulado, `?` saludo.
De la placa: `toggle`, `next`, `vol N`, `rec`, `cancel`, `send` y `A` (voz en base64, 16 kHz).

El puente usa el socket interno de gentle-stream porque es rápido; una actualización podría cambiarlo.

## Volver al programa original

`herramientas/restaurar_placa.sh`

## Derechos

La capibara y el logo son de The Capibara: no se pueden reutilizar. La letra Figtree usa licencia OFL (`arte/fuentes/OFL.txt`).

## Ajustar el toque

`uv run puente/gentlebara.py --calibrar` pide tocar cuatro círculos y guarda el ajuste en la placa.
El historial de canciones vive en `datos/canciones.json` (solo en esta Mac, máximo 40).

## Menú principal

Al encender aparece un planeta (`placa/src/planeta.cpp`). Desliza a los lados para girarlo, toca para entrar y, dentro de una herramienta, desliza a la derecha para regresar. Para sumar un lugar: sube `LUGARES`, agrega su nombre y color, y su dibujo en `lugar()`.

El dibujo corre en un procesador y el envío a la pantalla en el otro; quien dibuja solo pisa filas que ya salieron (`espera`).

Los sprites se regeneran con `uv run herramientas/manada.py` y luego `uv run herramientas/hacer_arte.py`.

## La manada, el walkie-talkie y tu consumo

- **La manada**: cada agente abierto en Gentle Shell es una capibara y sus subagentes son sus crías. Desliza a la izquierda (o toca a la vecina) para pasar a la siguiente y la tarjeta para hablarle. Si alguien te necesita, termina o falla, sale un aviso arriba. Si te hace una pregunta, la tarjeta la abre completa: elige una opción y confirma con ✓. Las que piden escribir, traen más de 12 opciones o no caben completas se contestan en la app.
- **Walkie-talkie**: mantén el dedo, habla y suelta. Verás el texto 4 segundos por si quieres cancelar (toca); mover mucho el dedo mientras hablas también cancela. El mensaje **gasta tokens** del agente. Si está trabajando, lo lee en su siguiente paso.
- **Tu consumo**: costo y tokens de hoy, 7 y 30 días, y cuánto llevas de los límites de tu plan. El costo es el precio de lista estimado por Gentle Shell; "fuera de tu plan" es lo que gastaron proveedores sin límites de suscripción conocidos. Solo se leen números de `~/.gentle-shell/agent/sessions`, nunca el texto.

`puente/manada.py` habla con `gentle-shell-server stdio`, el canal local de la propia app (protocolo 1). No arranca el servidor; una actualización podría cambiarlo.

A la placa: `g` y `G` agentes, `B` avance del walkie-talkie, `U` totales, `V` barras, `W` límites, `X` aviso, `Q` pregunta, `O` cada opción. De la placa: `habla id`, `suelta`, `anula`, `mira id`, `deja`, `contesta clave n`.

La clave resume el texto exacto de la pregunta: si cambia mientras la lees, la respuesta no se envía.
