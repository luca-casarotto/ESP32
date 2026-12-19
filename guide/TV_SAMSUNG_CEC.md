# TV Samsung UE40D5000 comandata da Claude via HDMI-CEC

La scheda MEC_ESP32 si collega a un ingresso HDMI libero della TV usando solo il filo
CEC (il bus di comando di Anynet+). Claude può così accendere la TV, metterla in standby,
chiederle se è accesa e, forse, cambiare ingresso. Si usa il firmware MEC_ESP32_CLAUDE
che hai già, con il nuovo file `cec_tv.h`: restano attivi Wi-Fi, ponte Cloudflare,
Bluetooth e pagina con i pulsanti.

## 1. Materiale

- 1 ESP32-C3 (la tua MEC_ESP32)
- 1 adattatore **HDMI maschio → morsettiera a vite** ("HDMI male breakout terminal", 5-8 €).
  Deve essere maschio, da infilare nella TV.
- 3 fili Dupont femmina–nudo (oppure saldati)
- 1 alimentatore USB 5 V e un cavo USB-C per tenere la scheda accesa vicino alla TV

## 2. Collegamenti

| HDMI (morsetto) | Segnale | ESP32-C3 | Note |
|---|---|---|---|
| 13 | CEC | **GPIO 4** | diretto. Linea open-drain a 3,3 V con pull-up nella TV: livelli compatibili, niente level shifter |
| 17 | massa DDC/CEC | **GND** | obbligatorio |
| 18 | +5 V | **5V** | consigliato: alcune TV ignorano un ingresso HDMI senza i 5 V. Non serve ad alimentare la scheda |

- GPIO 4 non è un pin di strapping. Da ora il firmware non lo offre più come uscita per `pin_scrivi`.
- Non collegare nessun altro morsetto: niente pin 19 (hot plug) e niente dati TMDS.
- Infila l'adattatore in un ingresso HDMI **libero** e annota quale (HDMI 1, 2, 3 o 4).
- Sulla TV attiva Anynet+: *Menu → Sistema → Anynet+ (HDMI-CEC) → Attivato* (il percorso può cambiare leggermente).

## 3. Ambiente di sviluppo

Arduino IDE, come per gli altri firmware: scheda **ESP32C3 Dev Module**, *USB CDC On Boot: Enabled*,
*Partition Scheme: Huge APP*. Non servono librerie nuove.

## 4. Firmware

Nella cartella `~/Documents/Claude/MEC_ESP32_CLAUDE` ci sono:

- `cec_tv.h` (nuovo): il protocollo CEC scritto da zero con `micros()`, senza librerie esterne;
- `MEC_ESP32_CLAUDE.ino` (aggiornato): nuovo comando `tv` e una riga "TV" nella pagina con i pulsanti.

In cima al file `.ino` imposta l'ingresso in cui hai infilato l'adattatore:

```cpp
#define CEC_PIN 4
#define CEC_INGRESSO_HDMI 1   // <- il numero dell'ingresso HDMI della TV
```

Poi carica il firmware sulla scheda (pulsante Carica). `secrets.h` non cambia.

Comandi JSON (dalla pagina, da Claude o con curl):

```json
{"cmd":"tv","azione":"accendi"}
{"cmd":"tv","azione":"standby"}
{"cmd":"tv","azione":"stato"}
{"cmd":"tv","azione":"ingresso","hdmi":2}
```

## 5. Ponte verso Claude

Ci sono quattro strumenti nuovi: `tv_accendi`, `tv_standby`, `tv_stato` e `tv_ingresso`.

- **Claude Desktop sul Mac**: `esp32_mcp/esp32_mcp_server.py` è già aggiornato. Chiudi e riapri Claude Desktop.
- **Claude da iPhone (ponte Cloudflare)**: pubblica il Worker aggiornato:
  ```bash
  cd ~/Documents/Claude/esp32-ponte && npx wrangler deploy
  ```

Accendere e spegnere una TV non è pericoloso, quindi non c'è un passo di conferma.
Il firmware fa al massimo 3 tentativi per ogni comando.

## 6. Test, in ordine

1. Il monitor seriale (115200) mostra l'IP come prima. Su `http://IP/` compare la riga **TV**.
2. TV accesa, premi **Stato** → `"tv":"accesa"`.
3. Premi **Standby** → la TV si spegne (LED rosso di standby).
4. Premi **Accendi** → la TV si riaccende sull'ultimo ingresso usato.
5. Con la TV in standby premi **Stato** → `"tv":"standby"`, oppure "nessuna risposta" se la TV in standby non risponde.
6. `curl -s -X POST http://IP/cmd -H 'Content-Type: application/json' -d '{"cmd":"tv","azione":"ingresso","hdmi":1}'` → la TV passa all'HDMI 1 **[da verificare]**: le Samsung del 2011 potrebbero ignorarlo.
7. In Claude: "spegni la TV", poi "la TV è accesa?" → usa `tv_standby` e poi `tv_stato`.

## 7. Problemi frequenti

| Sintomo | Causa probabile | Rimedio |
|---|---|---|
| "la TV non ha confermato" | Anynet+ spento, filo sul morsetto sbagliato, massa 17 mancante | Ricontrolla 13/17 e il menu Anynet+. Prova a collegare anche il 18 al 5V |
| "linea CEC sempre bassa" | GPIO in corto a massa o morsetto sbagliato | Scollega l'adattatore. `stato` deve tornare normale |
| Standby funziona, Accendi no | Questa TV accende solo da un ingresso "presente" | Collega il pin 18 ai 5 V e imposta `CEC_INGRESSO_HDMI` corretto |
| Funziona a volte | Disturbi da Wi-Fi o BLE sui tempi (tolleranza ±0,2 ms) | Riprova (già 3 tentativi). Se è frequente lo segnalo e passiamo alla periferica RMT |
| Dopo il caricamento la scheda non si collega al Mac | Cavo solo di ricarica, o porta da riautorizzare | Usa il cavo dati, consenti l'accessorio su macOS |
