# Notas técnicas

Para quien quiera modificar Gentlebara. Para instalarla, ve al [README](../README.md).

## Cómo está hecho

    placa (toques, voz)  --USB-->  puente (Python)  -->  gentle-stream
    placa (dibujo)       <--USB--  estado y espectro <--

- `placa/` programa del ESP32-S3. Cargar: `cd placa && pio run -t upload`
- `puente/gentlebara.py` une todo; `puente/oido.swift` transcribe
- `arte/` logo, poses y letra; `herramientas/hacer_arte.py` los convierte en `placa/src/arte.bin`
- `maqueta/` el diseño original 
- `respaldo/` copia de fábrica de la placa: **solo local, nunca se sube** (puede traer contraseñas de Wi-Fi)

Mensajes por USB, uno por línea. A la placa: `S` estado y espectro, `T` título, `H` texto oído, `F` fin de voz,
`C` componiendo, `D` listo, `E` error; de prueba: `P` captura, `Z x y [x2]` toque simulado, `?` saludo.
De la placa: `toggle`, `next`, `vol N`, `rec`, `cancel`, `send` y `A` (voz en base64, 16 kHz).

El puente usa el socket interno de gentle-stream porque es rápido; una actualización podría cambiarlo.

## Conexiones internas de la placa (V2)

| Pieza | Chip | Pines del ESP32-S3 |
|---|---|---|
| Pantalla (QSPI, 40 MHz) | CO5300 | datos 4, 5, 6, 7 · reloj 11 · selección 12 |
| Toque (I²C) | CST820, dirección `0x15` | SDA 15 · SCL 14 |
| Encendido de pantalla y toque (I²C) | expansor, dirección `0x20` | SDA 15 · SCL 14 |
| Micrófono (I²S + I²C) | ES8311, dirección `0x18` | BCLK 9 · WS 45 · DOUT 8 · DIN 10 · MCLK 16 |

La imagen de la V2 empieza en la columna 16; sin ese ajuste sale una franja verde a la derecha.

## Menú principal

Al encender aparece un planeta (`placa/src/planeta.cpp`). Desliza a los lados para girarlo, toca para entrar y, dentro de una herramienta, desliza a la derecha para regresar. Para sumar un lugar: sube `LUGARES`, agrega su nombre y color, y su dibujo en `lugar()`.

El dibujo corre en un procesador y el envío a la pantalla en el otro; quien dibuja solo pisa filas que ya salieron (`espera`).

Los sprites se regeneran con `uv run herramientas/manada.py` y luego `uv run herramientas/hacer_arte.py`.

`puente/manada.py` habla con `gentle-shell-server stdio`, el canal local de la propia app (protocolo 1). No arranca el servidor; una actualización podría cambiarlo.

A la placa: `g` y `G` agentes, `B` avance del walkie-talkie, `U` totales, `V` barras, `W` límites, `X` aviso, `Q` pregunta, `O` cada opción. De la placa: `habla id`, `suelta`, `anula`, `mira id`, `deja`, `contesta clave n`.

La clave resume el texto exacto de la pregunta: si cambia mientras la lees, la respuesta no se envía.

## Voz

La Mac hace la voz (`puente/voz.py`: `say`, tono más agudo, sin graves) y la manda comprimida: 16 kHz, IMA ADPCM, 40 ms por renglón. `RI` empieza, `R datos`, `RF` termina, `RX` calla. De la placa: `silencio` (la callaron), `voz 0/1` (el botón) y `voz lista` con la cuenta de renglones dañados. Cada renglón trae su punto de partida: si uno se pierde, los demás suenan bien.

Sin comprimir, el USB perdía renglones. La bocina usa el mismo ES8311 del micrófono y su amplificador es el pin 46; solo se prende mientras habla.

Solo se leen las primeras frases (`hablable`), sin código, tablas ni ligas. Mientras habla, la música baja al 30 %. Si la interrumpes hablando, los primeros 200 ms de tu mensaje van en silencio para que no se cuele su voz.

## WiFi

- `placa/src/enlace.cpp` es quien llama; `puente/red.py` espera en el puerto 47815. Por ahí viajan los mismos mensajes que por USB, más `~` cada 3 s como latido.
- TLS 1.2 con clave compartida de 32 bytes al azar y ECDHE, sin certificados. Con clave compartida, `NetworkClientSecure::connect()` **no** negocia el cifrado: hay que usar `setPlainStart()` y luego `startTLS()`, o la placa se cree unida sin haber comprobado nada.
- La red, la contraseña y la clave (`$red`, `$olvida`) solo se aceptan por USB. En la Mac, la clave vive en `datos/red.json`, legible solo por tu usuario y fuera de git.
- El radio necesita memoria rápida: con WiFi, la pantalla pasa de 250 a 160 filas ahí, y los bloques grandes del cifrado van a la PSRAM.
- Con cable, el radio se apaga. Sin respuesta en 10 s, la placa cuelga y vuelve a llamar.
