# Comandare la scheda da iPhone con Claude (Bluetooth + Wi-Fi)

La pagina **https://luca-casarotto.github.io/ESP32/** è una chat con Claude. Claude può leggere lo stato della scheda, accendere il LED, comandare le uscite GPIO e leggere gli ingressi. La scheda si raggiunge in due modi:

```
iPhone (pagina) ──► API di Claude
      │
      ├─ Bluetooth LE ─────────────────────► ESP32-C3   (da vicino, app Bluefy)
      └─ Wi-Fi: broker MQTT su internet ───► ESP32-C3   (da ovunque)
```

Perché così:
- Safari su iPhone non supporta il Bluetooth dalle pagine web. Serve **Bluefy**, un browser gratuito che lo supporta ([App Store](https://apps.apple.com/app/id1492822055)).
- Una pagina `https` non può chiamare `http://192.168.4.1` (il browser lo blocca), quindi per il Wi-Fi si passa da un broker MQTT con TLS.
- La chiave API di Claude non è nella repository: la inserisci tu nella pagina e resta salvata solo sul telefono ([CORS dell'API Anthropic](https://simonwillison.net/2024/Aug/23/anthropic-dangerous-direct-browser-access)).

## 1. Materiale
- 1 × ESP32-C3 (quella che hai già) con cavo USB-C dati
- 1 × iPhone con l'app **Bluefy** (gratuita)
- 1 × account **HiveMQ Cloud**, piano gratuito (broker MQTT)
- 1 × chiave API di Claude dalla [Console Anthropic](https://console.anthropic.com/) (a consumo: pochi centesimi per domanda)

## 2. Collegamenti
Per provare basta la scheda: il LED di bordo è su GPIO8 (SuperMini e DevKitM-1, [da verificare] sulla tua scheda; se non si accende cambia `LED_PIN`).

Per collegare un dispositivo usa solo queste uscite, a 3,3 V e pochi mA:

| GPIO ESP32-C3 | Uso | Note |
|---|---|---|
| 3, 4, 5, 6, 7, 10 | uscite che Claude può accendere | si spengono da sole dopo `durata_s` (max 300 s) |
| 0, 1, 3, 4, 5, 6, 7, 10 | ingressi leggibili | pull-up interno: 1 = aperto, 0 = a GND |
| 8 | LED di bordo | pin di strapping: usato solo come uscita dopo l'avvio |
| 2, 9, 18, 19 | non usati | strapping (2, 9) e USB (18, 19) |

Per carichi più grandi metti in mezzo un modulo relè su scheda isolata (o un transistor con resistenza di base da 1 kΩ). **Mai collegare direttamente il 230 V**: usa solo moduli relè certificati e chiusi, o una presa smart.

## 3. Ambiente di sviluppo
Lo stesso Arduino IDE / arduino-cli che hai già usato. In più, da Library Manager installa:
- **PubSubClient** di Nick O'Leary
- **ArduinoJson** di Benoit Blanchon (versione 7)

Impostazioni scheda: **ESP32C3 Dev Module**, **USB CDC On Boot: Enabled**, **Partition Scheme: Huge APP**.

Il firmware è stato compilato con successo con il core esp32 2.0.9 (usa 1,5 MB di flash, il 48%). Sul tuo Mac c'è il 2.0.17, compatibile.

## 4. Firmware
Cartella [`firmware/MEC_ESP32_CLAUDE/`](../firmware/MEC_ESP32_CLAUDE/):
1. Copia `secrets.example.h` come `secrets.h` nella stessa cartella.
2. In `secrets.h` metti: rete Wi-Fi (2,4 GHz; va bene anche l'hotspot dell'iPhone con "Massimizza compatibilità"), host, utente e password MQTT del passo 5. Il certificato `ROOT_CA` è già quello giusto per HiveMQ Cloud (Let's Encrypt ISRG Root X1).
3. Carica lo sketch come la volta scorsa.

Questo firmware sostituisce `MEC_ESP32_AP`: la scheda non crea più la sua rete, ma entra nel tuo Wi-Fi. Il Bluetooth funziona anche senza Wi-Fi.

## 5. Ponte verso Claude
**Broker MQTT (HiveMQ Cloud)**
1. Registrati su HiveMQ Cloud e crea un cluster gratuito (Serverless/Free).
2. Nella pagina del cluster copia l'**host** (tipo `xxxxxxxx.s1.eu.hivemq.cloud`).
3. In *Access Management* crea un utente e una password: vanno sia in `secrets.h` sia nella pagina.
4. Porte usate: 8883 (scheda, MQTT su TLS) e 8884 (pagina, WebSocket su TLS, percorso `/mqtt`).

**Chiave API di Claude**
1. Console Anthropic → *API Keys* → crea una chiave.
2. Imposta un **limite di spesa** mensile (Settings → Limits): la chiave resta salvata nel telefono, quindi è bene che abbia un tetto.

**La pagina**
1. Apri `https://luca-casarotto.github.io/ESP32/` in **Bluefy**.
2. Tocca *Impostazioni*: incolla chiave API, host, utente, password MQTT; lascia il prefisso `mec_esp32` (uguale a `MQTT_TOPIC`). *Salva e collega*.
3. Per averla come app: in Bluefy, condividi → *Aggiungi alla schermata Home*.

Modello predefinito: Claude Opus 5.5; puoi scegliere Sonnet 5.5 o Haiku 5.5, più economici.

**Sicurezza dei comandi**: ogni uscita accesa si spegne da sola dopo `durata_s`; la pagina chiede conferma prima di accendere un'uscita (si può disattivare nelle impostazioni); Claude non può usare pin diversi da quelli della tabella.

## 6. Test
1. Monitor seriale a 115200, RESET → `Bluetooth LE attivo: MEC_ESP32`, poi `Wi-Fi collegato, IP: …` e `MQTT: collegato`.
2. Dal Mac, nella stessa rete: `curl http://IP/stato` → JSON con `"wifi":true,"mqtt":true`.
3. In Bluefy, *Collega Bluetooth* → scegli `MEC_ESP32` → la pillola "Bluetooth: sì" diventa verde.
4. Scrivi "com'è la scheda?" → compare la riga grigia `esp32_stato … → {"ok":true,…}` e Claude risponde con temperatura e stato.
5. Scrivi "accendi il LED" → il LED si accende; "spegni tutto" → si spegne.
6. Spegni il Bluetooth dell'iPhone e riprova il punto 4: ora la pillola "Wi-Fi/MQTT: sì" è verde e il comando passa da internet.
7. "Accendi GPIO 4 per 5 secondi" → la pagina chiede conferma; dopo 5 s il seriale scrive `Uscita 4 spenta (timeout)`.

## 7. Problemi frequenti
| Sintomo | Causa probabile | Rimedio |
|---|---|---|
| Il pulsante *Collega Bluetooth* è grigio | la pagina è aperta in Safari | aprila in Bluefy |
| `MQTT: errore -2` nel seriale | host o porta sbagliati, certificato, Wi-Fi senza internet | controlla `MQTT_HOST` e la porta 8883; prova a fare ping del Wi-Fi |
| `MQTT: errore 4` o `5` | utente o password MQTT errati / senza permessi | ricrea le credenziali in Access Management |
| "nessuna risposta dalla scheda entro 8 s" | la scheda non è collegata a quel canale, o topic diverso | stesso prefisso in pagina e `MQTT_TOPIC`; guarda il seriale |
| "Chiave API non valida" | chiave copiata male o revocata | reincollala nelle impostazioni |
| Wi-Fi non si collega | rete a 5 GHz o hotspot senza "Massimizza compatibilità" | usa una rete a 2,4 GHz |
