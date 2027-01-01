<div align="center">

# Gentlebara

**Una capibara de escritorio que controla tu música, cuida a tus agentes de IA y cuenta tus tokens.**

Vive en una pantallita ESP32 de 1.8" conectada a tu Mac por USB o por WiFi.

![Las pantallas de Gentlebara: el planeta, el reproductor, la manada, el walkie-talkie y tu consumo](docs/pantallas.png)

</div>

> Proyecto independiente y no oficial, compatible con [Gentle Shell](https://github.com/Gentleman-Programming/gentle-shell-gpui).
>
> **English:** Gentlebara is a desk capybara on a Waveshare ESP32-S3 AMOLED board. Over USB or encrypted WiFi it controls Gentle Shell's music, shows your AI agents, lets you talk to them, and tracks token usage. macOS 26 only. The interface, voice input and docs are in Spanish.

## Qué hace

| Lugar | Para qué sirve |
|---|---|
| **Reproductor** | Pausa, volumen, tus canciones, y pedir música con la voz |
| **La manada** | Cada agente es una capibara y sus subagentes, sus crías. Te avisa si alguien te necesita y puedes contestarle |
| **Walkie-talkie** | Mantén el dedo, habla y suelta: tu mensaje le llega al agente |
| **Tu consumo** | Costo y tokens de hoy, 7 y 30 días, y cuánto llevas de tu plan |

## Qué necesitas

**La placa:** [Waveshare ESP32-S3-Touch-AMOLED-1.8](https://docs.waveshare.com/ESP32-S3-Touch-AMOLED-1.8), **versión V2**, y un cable USB-C **que pase datos** (algunos solo cargan). No hay que soldar nada.

> [!IMPORTANT]
> La V1 se ve igual, pero trae otra pantalla (SH8601) y otro táctil (FT3168): **este programa no es para ella**. Confirma con el vendedor que sea V2 (CO5300 y CST820).

**Tu MacBook:**

- macOS 26 o posterior. Probado en una Mac con Apple Silicon; en Intel no se ha probado.
- [Gentle Shell](https://github.com/Gentleman-Programming/gentle-shell-gpui/releases), instalado en Aplicaciones y abierto al menos una vez, con su reproductor de música instalado.
- [Xcode](https://apps.apple.com/app/xcode/id497799835), abierto una vez para que termine de instalarse. Lo usa el dictado.
- [Homebrew](https://brew.sh).

## Instalación

### 1. Instala las herramientas

```bash
brew install git uv platformio
```

### 2. Descarga el proyecto

```bash
git clone https://github.com/lorenzoarellano/gentlebara.git
```

```bash
cd gentlebara
```

Déjalo en una carpeta definitiva. Si después lo mueves, repite el paso 6.

### 3. Conecta la placa y comprueba que tu Mac la vea

```bash
ls /dev/cu.usbmodem*
```

Debe salir algo como `/dev/cu.usbmodem1101`. Si no sale nada, prueba otro cable.

### 4. Guarda el programa original (recomendado)

El paso 5 lo reemplaza. Esta copia te permite regresar:

```bash
mkdir -p respaldo && uvx esptool --chip esp32s3 read-flash 0 0x1000000 respaldo/gentlebara-placa-original-16MB.bin
```

> [!WARNING]
> No compartas ese archivo: si la placa ya se conectó a una red, puede contener la contraseña de tu Wi-Fi. Git lo ignora.

### 5. Carga Gentlebara en la placa

```bash
pio run -d placa -t upload
```

La primera vez descarga varias herramientas y tarda unos minutos. Termina con `SUCCESS`.
Al encender, la placa pide **tocar cuatro círculos** para ajustar el toque; después la capibara te enseña los gestos en unos 30 segundos. Puedes saltarte esa parte y repetirla cuando quieras: entra al último lugar del planeta, **Algo está creciendo**, y toca **Ver los gestos**.

### 6. Enciende el puente

El puente es el programa de tu Mac que habla con la placa. Este comando lo deja corriendo y lo abre cada vez que inicias sesión:

```bash
herramientas/arranque.sh instalar
```

La primera vez prepara el dictado y puede tardar un poco. Para comprobarlo:

```bash
herramientas/arranque.sh estado
```

Si dice `state = running` y `Gentlebara conectado`, ya está. macOS puede avisar que `uv` se ejecuta en segundo plano: es el puente.

## Cómo se usa

| Gesto | Qué hace |
|---|---|
| Deslizar a los lados en el planeta | Cambia de lugar |
| Tocar en el planeta | Entra |
| Deslizar a la derecha | Regresa |
| Deslizar hacia abajo | Baja la cortina: volumen, brillo, voz, música, WiFi, avisos, giro fijo y linterna |
| Tocar la bocinita del volumen | Silencia la música; otro toque la regresa |
| Botón Voz de la cortina | Prende o apaga que lea en voz alta las respuestas del walkie-talkie |
| Tocar la pantalla mientras lee una respuesta | La calla |
| Deslizar hacia arriba en la cortina | La cierra |
| Deslizar a la izquierda en el reproductor | Tus canciones |
| Deslizar a la izquierda en La manada | Siguiente agente |
| Micrófono, y luego ✓ | Pide música con tus palabras (✕ cancela) |
| Mantener el dedo en el walkie-talkie | Habla; al soltar tienes 4 segundos para tocar y cancelar |

Muestra hasta 8 agentes. Las preguntas que piden escribir, traen más de 12 opciones o no caben completas se contestan en la app.

## Cómo está por dentro

![Diagrama: el ESP32-S3 recibe el toque y la voz, usa la memoria, dibuja en la pantalla y se comunica con la Mac por USB-C](docs/placa.svg)

Cuando un agente te responde, tu Mac convierte las primeras frases en voz y la placa las dice por su bocina. Se hace sin internet, con Paulina, una voz de macOS. Para oírla: `uv run herramientas/oir_voz.py "Hola"`.

La placa también acepta una batería opcional; Gentlebara todavía no la usa.

```mermaid
flowchart LR
    P["Placa<br/>dibuja, toque y voz"] <-->|USB o WiFi cifrado| U["Puente<br/>en tu Mac"]
    U <--> M["Música<br/>gentle-stream"]
    U <--> A["Agentes<br/>Gentle Shell"]
    U --> D["Dictado<br/>de macOS"]
```

### Sin cable

Con la placa conectada por USB, corre esto en tu Terminal y sigue las preguntas:

```bash
uv run herramientas/wifi.py
```

Solo usa redes de 2.4 GHz, y tu Mac debe estar en la misma. La contraseña va de tu teclado a la placa por el cable: no se guarda en la Mac. La conexión va cifrada (TLS) con una clave que solo tienen tu Mac y tu placa; sin ella nadie puede mandarle órdenes. La contraseña y la clave quedan guardadas **sin cifrar** dentro de la placa: antes de regalarla o venderla, corre `uv run herramientas/wifi.py --olvida`.

Si hay cable, lo usa; si lo quitas, se cambia sola al WiFi. En ambos casos necesita tu Mac encendida y despierta. Los pines y el protocolo están en las [notas técnicas](docs/TECNICO.md).

## Privacidad y gasto

- Tu voz se transcribe **en tu Mac**. macOS puede descargar una vez el modelo de voz.
- **Pedir música con la voz y hablarles o contestarles a los agentes gasta tokens** y envía ese texto al modelo que tengas configurado en Gentle Shell.
- Para el consumo solo se usan los números de tus sesiones, no el texto. El costo es una estimación con precios de lista, no tu factura.
- El registro (`~/Library/Logs/Gentlebara`) no guarda lo que dictas.

## Si algo falla

| Problema | Qué hacer |
|---|---|
| La Mac no ve la placa | Usa un cable de datos. Si sigue igual, desconéctala, mantén **BOOT** mientras la conectas y suelta |
| `port is busy` o no carga el programa | El puente ocupa el puerto: `herramientas/arranque.sh quitar`, carga, y luego `instalar` |
| Colores raros, franja verde o pantalla negra | Es probable que tu placa sea V1 |
| No aparecen los agentes | Abre Gentle Shell y al menos un agente |
| No suena la música | Comprueba que el reproductor funcione dentro de Gentle Shell |
| No oye lo que dictas | Necesita macOS 26 y Xcode. Abre Xcode una vez, borra `puente/oido` si existe y ejecuta `herramientas/arranque.sh reiniciar` |
| El toque está desfasado | `herramientas/arranque.sh quitar`, luego `uv run puente/gentlebara.py --calibrar`; al terminar, Ctrl+C e `instalar` |
| Dejó de funcionar al actualizar Gentle Shell | Usa sus canales internos, que pueden cambiar. [Abre un issue](https://github.com/lorenzoarellano/gentlebara/issues) |

## Actualizar o desinstalar

**Actualizar:** `herramientas/arranque.sh quitar`, `git pull`, y repite los pasos 5 y 6.

**Desinstalar:** `herramientas/arranque.sh quitar`. Para regresar la placa a su programa original, con la copia del paso 4:

```bash
herramientas/restaurar_placa.sh
```

## Licencia

El código es libre, con licencia [MIT](LICENSE).

**La capibara, el logo y sus dibujos** (`arte/`, `maqueta/`, `docs/pantallas.png` y `placa/src/arte.bin`) son de The Capibara y no están incluidos en esa licencia: puedes usarlos para instalar Gentlebara, pero no en otros productos. Si publicas tu propia versión, cambia el personaje. La letra Figtree usa la licencia [OFL](arte/fuentes/OFL.txt).
