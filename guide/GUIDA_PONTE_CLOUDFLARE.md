# Claude da iPhone anche a Mac spento: ponte su Cloudflare (gratis)

```
Claude (iPhone, web, Desktop) ──HTTPS──► ponte su Cloudflare (sempre acceso) ◄──ogni 2 s── ESP32-C3 (Wi-Fi di casa)
          connettore personalizzato             Worker + database D1
```

- **Costi**: zero. Piano gratuito di Cloudflare Workers e D1 (la scheda fa ~43.000 richieste al giorno, sotto il limite di 100.000); i connettori personalizzati sono inclusi nei piani Claude ([Anthropic](https://support.claude.com/en/articles/11175166-custom-connectors)).
- **Sicurezza**: due codici segreti, mai nella repository né in chat. `MCP_TOKEN` lo conosce solo Claude (connettore); `DEVICE_TOKEN` solo la scheda. Senza, il ponte risponde 401. Le uscite si spengono comunque da sole dopo `durata_s`.
- **Ritardo**: un comando arriva alla scheda entro ~2 s.

## 1. Materiale
- Account Cloudflare gratuito
- Node.js sul Mac (per `npx wrangler`)
- Scheda con firmware `MEC_ESP32_CLAUDE` e Wi-Fi configurato

## 2. Pubblicare il ponte
Dalla cartella `ponte-cloudflare/`:
```
npx wrangler login                       # si apre il browser: consenti
npx wrangler d1 create esp32-ponte       # copia database_id in wrangler.toml
npx wrangler d1 execute esp32-ponte --remote --file schema.sql
openssl rand -hex 24 | npx wrangler secret put MCP_TOKEN      # annotalo in un file privato
openssl rand -hex 24 | npx wrangler secret put DEVICE_TOKEN   # idem
npx wrangler deploy                      # stampa l'indirizzo https://esp32-ponte.<tuo>.workers.dev
```
(Genera ogni codice una volta, salvalo in un file con permessi 600 e passalo a `secret put`.)

## 3. Firmware
In `secrets.h` aggiungi:
```
#define PONTE_URL    "https://esp32-ponte.<tuo>.workers.dev"
#define DEVICE_TOKEN "<il DEVICE_TOKEN>"
```
Metti `ponte_ca.h` (nella repo) nella cartella dello sketch, compila e carica. Il seriale scrive `Ponte Cloudflare: attivo`.

## 4. Connettore in Claude
claude.ai → Impostazioni → Connettori → **Aggiungi connettore personalizzato**:
- URL: `https://esp32-ponte.<tuo>.workers.dev/mcp`
- Accesso: **chiave API**, inviata come `Authorization: Bearer`, valore = `MCP_TOKEN`

Il connettore vale anche nell'app Claude su iPhone. In una chat attivalo e chiedi "accendi il LED della scheda".

## 5. Test
1. `curl https://esp32-ponte.<tuo>.workers.dev/` → `Ponte ESP32 attivo.`
2. Senza codice: `curl -X POST .../mcp` → 401.
3. Seriale della scheda: nessun errore `Ponte: risposta ...`.
4. Da Claude: "com'è la scheda?" → risponde con `ultimo_contatto_s` di pochi secondi.

## 6. Problemi frequenti
| Sintomo | Causa | Rimedio |
|---|---|---|
| "la scheda non ha risposto … ultimo contatto: mai" | `PONTE_URL`/`DEVICE_TOKEN` sbagliati o firmware vecchio | controlla `secrets.h` e il seriale |
| Seriale: `Ponte: risposta 401` | `DEVICE_TOKEN` diverso da quello del ponte | rigeneralo e rifai `secret put` + firmware |
| Seriale: `Ponte: risposta -1` | TLS/certificato o Wi-Fi | verifica il Wi-Fi; aggiorna `ponte_ca.h` |
| Claude dice che il connettore non risponde | URL senza `/mcp` o token errato | ricontrolla il connettore |

## 7. Scheda lontana da casa: hotspot del telefono
La scheda può stare su un caricatore USB qualsiasi (5 V, anche 1 A basta) e usare la rete dati del telefono. Claude, sullo stesso telefono, la comanda come sempre attraverso il connettore: il ponte è su internet, quindi non importa dove sia la scheda.

```
iPhone (hotspot + app Claude) ──dati mobili──► ponte Cloudflare ◄──hotspot── ESP32-C3 sul caricatore
```

1. **iPhone**: Impostazioni → Hotspot personale → attiva **Consenti ad altri di accedere** e **Massimizza compatibilità** (la scheda vede solo i 2,4 GHz). Il nome della rete è il nome dell'iPhone (Impostazioni → Generali → Info → Nome).
2. **secrets.h**: aggiungi la seconda rete (la prima resta quella di casa):
   ```
   #define WIFI2_SSID     "iPhone di ..."
   #define WIFI2_PASSWORD "<password dell'hotspot>"
   ```
3. Ricarica il firmware dal Mac (una volta sola). Da quel momento la scheda prova la rete di casa e, se non la trova, l'hotspot; alterna ogni 15 s finché una delle due risponde.
4. **Test**: stacca la scheda dal Mac, mettila sul caricatore, attiva l'hotspot. Entro ~30 s l'iPhone mostra "1 connessione"; chiedi a Claude "com'è la scheda?" → `rete` = nome dell'hotspot.

Limiti:
- **Dati mobili**: sull'hotspot la scheda interroga il ponte ogni 5 s invece di 2 (cambia con `#define PONTE_POLL_HOTSPOT_MS` in `secrets.h`). Ordine di grandezza: 10-20 MB al giorno [da verificare in Impostazioni → Cellulare → Hotspot personale]. Spegni l'hotspot quando non serve.
- **Ritardo**: fino a ~5 s per comando sull'hotspot.
- **Distanza**: la scheda deve restare entro qualche metro dal telefono (antenna piccola, potenza ridotta).
- **Hotspot che si spegne**: se l'iPhone resta senza dispositivi collegati per un po' l'hotspot si spegne; quando lo riaccendi la scheda si ricollega da sola entro ~30 s.
