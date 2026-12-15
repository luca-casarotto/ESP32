# ESP32-C3 come rete Wi-Fi "MEC_ESP32" con pagina di stato

La scheda crea la sua rete Wi-Fi (access point). Il telefono ci si collega e apre una pagina di stato su http://192.168.4.1. Non serve il router di casa né internet.

## 1. Materiale
- 1 × ESP32-C3 (quella già collegata al Mac, porta `/dev/cu.usbmodem1101`)
- 1 × cavo USB-C dati (quello che usi già)
- 1 × telefono (iPhone o Android)

Nessun hardware aggiuntivo, costo 0 €.

## 2. Collegamenti
Nessuno: la scheda è alimentata dalla USB-C a 5 V e il Wi-Fi è integrato. Non si usano GPIO, quindi nessun pin di strapping coinvolto.

## 3. Ambiente di sviluppo (Arduino IDE 2)
1. Scarica Arduino IDE 2 da https://www.arduino.cc/en/software e installalo.
2. Arduino IDE → Settings → "Additional boards manager URLs": incolla
   `https://espressif.github.io/arduino-esp32/package_esp32_index.json`
3. Boards Manager → cerca "esp32" → installa **esp32 by Espressif Systems** (versione 3.3.x, la serie attuale).
4. Tools → Board → esp32 → **ESP32C3 Dev Module**.
5. Tools → **USB CDC On Boot: Enabled** (indispensabile per vedere il monitor seriale sulla USB nativa).
6. Tools → Port → `/dev/cu.usbmodem1101`.

## 4. Firmware
Cartella `MEC_ESP32_AP/` con due file (devono stare nella stessa cartella, con lo stesso nome della cartella per il `.ino`):
- `MEC_ESP32_AP.ino` — il programma
- `secrets.h` — nome rete e password. **Cambia `AP_PASSWORD`** con una tua password di almeno 8 caratteri. Non incollarla in chat.

Cosa fa il firmware:
- crea la rete `MEC_ESP32` (WPA2, canale 6, max 4 dispositivi), IP fisso 192.168.4.1;
- `/` → pagina di stato che si aggiorna ogni 5 s (tempo di accensione, dispositivi collegati, memoria libera, temperatura del chip, MAC);
- `/stato` → lo stesso in JSON (servirà più avanti per il ponte verso Claude);
- un piccolo DNS "portale": appena ti colleghi, il telefono apre da solo la pagina;
- potenza di trasmissione ridotta a 8,5 dBm: su molte SuperMini rende la rete più stabile (vicino alla scheda basta e avanza).

Caricamento: apri `MEC_ESP32_AP.ino` → pulsante **Upload** (freccia). Se l'upload non parte: tieni premuto **BOOT**, premi e rilascia **RESET**, rilascia BOOT, poi riprova l'upload; alla fine premi RESET.

## 5. Ponte verso Claude
Non serve per ora. L'endpoint `/stato` è già pronto per quando vorrai collegarlo (architettura A).

## 6. Test
1. **Monitor seriale** (115200 baud), premi RESET → vedi `Rete: MEC_ESP32` e `Apri dal telefono: http://192.168.4.1`.
2. **Telefono → Impostazioni Wi-Fi** → compare `MEC_ESP32`; inserisci la password → collegato.
3. Si apre da sola la pagina "MEC_ESP32" (oppure apri il browser su `http://192.168.4.1`) → vedi la tabella e "Dispositivi collegati: 1".
4. Dopo 5 s il tempo di accensione aumenta → la pagina si aggiorna.
5. Tocca "Stato in JSON" → vedi qualcosa come `{"uptime_s":42,"client":1,...}`.

## 7. Problemi frequenti
| Sintomo | Causa probabile | Rimedio |
|---|---|---|
| La rete MEC_ESP32 non compare | password < 8 caratteri (il seriale scrive ERRORE) oppure antenna debole | password più lunga; avvicina il telefono; prova `WIFI_POWER_5dBm` o togli la riga `setTxPower` |
| Monitor seriale vuoto | "USB CDC On Boot" disabilitato | Tools → USB CDC On Boot: Enabled e ricarica |
| Upload fallisce / porta sparita | la scheda non è in modalità download | sequenza BOOT + RESET (sezione 4) |
| Il telefono si scollega da solo | il telefono vede "nessuna connessione a internet" | Android: "Mantieni connessione"; iPhone: dopo il portale scegli "Usa senza internet"; disattiva "Dati mobili" o "Assist Wi-Fi" se continua |
| Errore di compilazione su `WebServer`/`DNSServer` | core esp32 vecchio (2.x) | aggiorna "esp32 by Espressif" alla 3.3.x |
