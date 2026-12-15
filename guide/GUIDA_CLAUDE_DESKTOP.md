# Comandare la scheda da Claude Desktop (senza costi API)

Architettura A: un piccolo **server MCP** in Python gira sul Mac e Claude Desktop lo usa come strumenti. Il server parla con la scheda nella rete di casa (`POST http://192.168.1.51/cmd`). Funziona con l'abbonamento Claude: **nessuna chiave API, nessun costo in più**.

```
Claude Desktop (Mac) ──► server MCP esp32 (Python, sul Mac) ──HTTP──► ESP32-C3 (192.168.1.51)
```

Limiti: il Mac e la scheda devono stare sulla stessa rete Wi-Fi. Dall'iPhone, fuori casa, serve invece la pagina web con la chiave API o il broker MQTT.

## 1. Materiale
- La scheda con il firmware `MEC_ESP32_CLAUDE` (versione con `/cmd`) e il Wi-Fi configurato in `secrets.h`
- Claude Desktop sul Mac, con l'abbonamento Claude
- Python 3.10 o più recente sul Mac

## 2. Collegamenti
Nessuno in più: la scheda è nella rete di casa. Uscite e ingressi sono gli stessi della [guida della pagina iPhone](GUIDA_PAGINA_IPHONE.md#2-collegamenti).

## 3. Ambiente
```
cd ~/Documents/Claude/esp32_mcp
python3 -m venv .venv
.venv/bin/pip install "mcp>=2,<3"
```
(`mcp` 2.x: la classe si chiama `MCPServer`, non più `FastMCP`.)

## 4. Firmware
Carica `firmware/MEC_ESP32_CLAUDE` aggiornato: aggiunge `POST /cmd`, che accetta lo stesso JSON di Bluetooth e MQTT. Il tuo `secrets.h` resta com'è.

## 5. Ponte verso Claude
1. Copia [`mcp/esp32_mcp_server.py`](../mcp/esp32_mcp_server.py) in `~/Documents/Claude/esp32_mcp/`.
2. In `~/Library/Application Support/Claude/claude_desktop_config.json` aggiungi, dentro `mcpServers`:
```json
"esp32": {
  "command": "/Users/luca_mec/Documents/Claude/esp32_mcp/.venv/bin/python",
  "args": ["/Users/luca_mec/Documents/Claude/esp32_mcp/esp32_mcp_server.py"],
  "env": { "ESP32_URL": "http://192.168.1.51" }
}
```
3. Chiudi Claude Desktop del tutto (Cmd+Q) e riaprilo.

Sicurezza: Claude Desktop chiede il tuo permesso prima di usare uno strumento; le uscite si spengono da sole dopo `durata_s` (massimo 300 s); il server accetta solo i pin consentiti.

Se l'IP della scheda cambia, conviene riservarlo nella iliadbox (DHCP statico) oppure aggiornare `ESP32_URL`.

## 6. Test
1. `curl -X POST -H 'Content-Type: application/json' -d '{"id":"t","cmd":"stato"}' http://192.168.1.51/cmd` → JSON con `"ok":true`.
2. Claude Desktop → icona degli strumenti: compare **esp32** con 5 strumenti.
3. Chiedi "com'è la scheda ESP32?" → Claude chiede il permesso per `esp32_stato` e risponde con temperatura e Wi-Fi.
4. "Accendi il LED" → il LED si accende.

## 7. Problemi frequenti
| Sintomo | Causa probabile | Rimedio |
|---|---|---|
| esp32 non compare tra gli strumenti | JSON di configurazione non valido o Claude non riavviato | controlla virgole e parentesi; Cmd+Q e riapri; guarda `~/Library/Logs/Claude/mcp-server-esp32.log` |
| "scheda non raggiungibile" | IP cambiato o scheda spenta | `curl http://IP/stato`; controlla l'IP nel monitor seriale |
| `ModuleNotFoundError: mcp.server.mcpserver` | installato `mcp` 1.x | `.venv/bin/pip install -U "mcp>=2,<3"` |
| errore di sintassi all'avvio del server | Python 3.9 di sistema | usa Python 3.10+ (es. `brew install python` o `uv`) |
