# ESP32 — collegare i miei dispositivi a Claude

Progetto per collegare a Claude, tramite una scheda **ESP32-C3**, i dispositivi che possiedo.

## Contenuto
| Cartella | Cosa c'è |
|---|---|
| [`firmware/MEC_ESP32_AP/`](firmware/MEC_ESP32_AP/) | Firmware Arduino: la scheda crea la rete Wi-Fi `MEC_ESP32` (http://192.168.4.1, pagina di stato e `/stato` in JSON) e si annuncia in Bluetooth LE come `MEC_ESP32`. |
| [`firmware/MEC_ESP32_CLAUDE/`](firmware/MEC_ESP32_CLAUDE/) | Firmware per comandare la scheda da Claude: Bluetooth LE (Nordic UART) + Wi-Fi con MQTT su TLS. |
| [`mcp/esp32_mcp_server.py`](mcp/esp32_mcp_server.py) | Server MCP per **Claude Desktop** sul Mac: comandi alla scheda in rete locale, senza chiave API ([guida](guide/GUIDA_CLAUDE_DESKTOP.md)). |
| [`ponte-cloudflare/`](ponte-cloudflare/) | Ponte gratuito su Cloudflare: Claude (anche da iPhone) comanda la scheda a Mac spento ([guida](guide/GUIDA_PONTE_CLOUDFLARE.md)). |
| [`docs/`](docs/) | La pagina iPhone **https://luca-casarotto.github.io/ESP32/**: chat con Claude che comanda la scheda. |
| [`guide/GUIDA_PAGINA_IPHONE.md`](guide/GUIDA_PAGINA_IPHONE.md) | Guida per la pagina iPhone: HiveMQ, chiave API, Bluefy, test. |
| [`guide/GUIDA_MEC_ESP32.md`](guide/GUIDA_MEC_ESP32.md) | Guida completa: materiale, Arduino IDE, caricamento, test, problemi frequenti. |
| [`guide/MI_BOX_3S.md`](guide/MI_BOX_3S.md) | Xiaomi Mi Box 3S (MDZ-19-AA): metterlo in italiano via ADB. |

## Password e chiavi
`secrets.h` **non è nella repository** (vedi `.gitignore`). Per compilare:
1. copia `secrets.example.h` come `secrets.h` nella stessa cartella dello sketch;
2. metti le tue password. La chiave API di Claude non va mai qui: si inserisce solo nella pagina, sul telefono.

## Scheda
ESP32-C3 collegata al Mac via USB-C nativa (`/dev/cu.usbmodem1101`). Core Arduino-ESP32 by Espressif, scheda "ESP32C3 Dev Module", Partition Scheme "Huge APP" (Wi-Fi + BLE).
