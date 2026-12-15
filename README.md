# ESP32 — collegare i miei dispositivi a Claude

Progetto per collegare a Claude, tramite una scheda **ESP32-C3**, i dispositivi che possiedo.

## Contenuto
| Cartella | Cosa c'è |
|---|---|
| [`firmware/MEC_ESP32_AP/`](firmware/MEC_ESP32_AP/) | Firmware Arduino: la scheda crea la rete Wi-Fi `MEC_ESP32` (http://192.168.4.1, pagina di stato e `/stato` in JSON) e si annuncia in Bluetooth LE come `MEC_ESP32`. |
| [`guide/GUIDA_MEC_ESP32.md`](guide/GUIDA_MEC_ESP32.md) | Guida completa: materiale, Arduino IDE, caricamento, test, problemi frequenti. |
| [`guide/MI_BOX_3S.md`](guide/MI_BOX_3S.md) | Xiaomi Mi Box 3S (MDZ-19-AA): metterlo in italiano via ADB. |

## Password e chiavi
`secrets.h` **non è nella repository** (vedi `.gitignore`). Per compilare:
1. copia `firmware/MEC_ESP32_AP/secrets.example.h` come `secrets.h` nella stessa cartella;
2. metti la tua password (almeno 8 caratteri).

## Scheda
ESP32-C3 collegata al Mac via USB-C nativa (`/dev/cu.usbmodem1101`). Core Arduino-ESP32 by Espressif, scheda "ESP32C3 Dev Module", Partition Scheme "Huge APP" (Wi-Fi + BLE).
