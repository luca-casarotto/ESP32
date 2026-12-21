/*
  MEC_ESP32_CLAUDE - ESP32-C3 comandabile da Claude tramite la pagina iPhone
  https://luca-casarotto.github.io/ESP32/

  Due canali, stessi comandi:
   - Bluetooth LE: servizio "Nordic UART" (UUID 6E400001-...), per Bluefy su iPhone;
   - Wi-Fi + MQTT con TLS (es. HiveMQ Cloud): topic <MQTT_TOPIC>/cmd e <MQTT_TOPIC>/res;
   - Wi-Fi in rete locale: POST http://IP/cmd (per il server MCP di Claude Desktop sul Mac);
   - ponte su Cloudflare (se PONTE_URL è in secrets.h): la scheda chiede i comandi ogni 2 s,
     così Claude (anche da iPhone, connettore personalizzato) la comanda a Mac spento.

  Protocollo: una riga JSON per comando, terminata da '\n'.
    {"id":"a1","cmd":"stato"}
    {"id":"a2","cmd":"led","acceso":true}
    {"id":"a3","cmd":"pin_scrivi","pin":5,"valore":1,"durata_s":10}
    {"id":"a4","cmd":"pin_leggi","pin":3}
    {"id":"a5","cmd":"tutto_spento"}
    {"id":"a6","cmd":"tv","azione":"accendi"}      // anche "standby", "stato",
    {"id":"a7","cmd":"tv","azione":"ingresso","hdmi":2}   // HDMI-CEC, vedi cec_tv.h
  Risposta: {"id":"a1","ok":true,...} oppure {"id":"a1","ok":false,"errore":"..."}

  Sicurezza: ogni uscita accesa con pin_scrivi torna a 0 da sola dopo durata_s
  (default 10 s, massimo 300 s). Usare le uscite solo per pilotare moduli a bassa
  tensione (relè su scheda isolata, LED, ingressi logici a 3,3 V).

  Arduino IDE: scheda "ESP32C3 Dev Module", USB CDC On Boot: Enabled,
  Partition Scheme: Huge APP. Librerie: PubSubClient (Nick O'Leary), ArduinoJson (Benoit Blanchon).
*/
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <WebServer.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>
#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLE2902.h>
#include "esp_wpa2.h"   // per spegnere la modalità WPA2-Enterprise prima delle reti con password
#include "secrets.h"
// HDMI-CEC verso la TV: GPIO della linea CEC e ingresso HDMI della TV
// in cui è infilato l'adattatore (guida: guide/TV_SAMSUNG_CEC.md)
#define CEC_PIN 4
#define CEC_INGRESSO_HDMI 1
#include "cec_tv.h"
#ifdef PONTE_URL
#include <HTTPClient.h>
#include "ponte_ca.h"
#endif
#ifdef EDUROAM_USER
#include "eduroam_ca.h"
#endif

// ---------- Pin ----------
// LED di bordo: GPIO8 su SuperMini e DevKitM-1 [da verificare sulla tua scheda].
// GPIO8 è un pin di strapping: va bene come uscita dopo l'avvio.
const int  LED_PIN = 8;
const bool LED_ATTIVO_BASSO = true;      // SuperMini: il LED si accende con LOW

// Uscite consentite a Claude (niente pin di strapping 2/8/9, niente USB 18/19,
// niente GPIO4 che è la linea HDMI-CEC verso la TV)
const int PIN_USCITE[]  = {3, 5, 6, 7, 10};
// Ingressi leggibili
const int PIN_INGRESSI[] = {0, 1, 3, 5, 6, 7, 10};
const unsigned long DURATA_DEFAULT_S = 10;
const unsigned long DURATA_MAX_S     = 300;

// Scadenza (millis) di ogni uscita accesa; 0 = spenta
unsigned long scadenzaPin[22] = {0};
bool ledAcceso = false;

// ---------- Rete ----------
WiFiClientSecure tls;
PubSubClient mqtt(tls);
WebServer server(80);
String topicCmd = String(MQTT_TOPIC) + "/cmd";
String topicRes = String(MQTT_TOPIC) + "/res";
unsigned long ultimoTentativoMqtt = 0;
// Reti Wi-Fi conosciute, in ordine di preferenza. Finché non è collegata la scheda
// ripete all'infinito: scansione -> prova le reti note visibili -> nuova scansione.
// 0 = casa (WIFI_*), 1 = hotspot iPhone (WIFI2_*), poi eduroam (EDUROAM_*, WPA2-Enterprise PEAP).
struct Rete { const char *ssid; const char *pass; bool enterprise; };
const Rete RETI[] = {
  {WIFI_SSID, WIFI_PASSWORD, false},
#ifdef WIFI2_SSID
  {WIFI2_SSID, WIFI2_PASSWORD, false},
#endif
#ifdef EDUROAM_USER
  {"eduroam", EDUROAM_PASSWORD, true},
#endif
};
const int N_RETI = sizeof(RETI) / sizeof(RETI[0]);
int reteCorrente = -1;                   // -1 = nessun tentativo ancora
// MQTT si attiva solo quando in secrets.h c'è un host vero (non il segnaposto):
// così i tentativi a vuoto non rallentano Bluetooth e HTTP.
const bool MQTT_ATTIVO = strstr(MQTT_HOST, "IL_TUO_CLUSTER") == nullptr && strlen(MQTT_HOST) > 0;

// ---------- Bluetooth LE (Nordic UART Service) ----------
#define NUS_SERVICE "6E400001-B5A3-F393-E0A9-E50E24DCCA9E"
#define NUS_RX      "6E400002-B5A3-F393-E0A9-E50E24DCCA9E"   // il telefono scrive qui
#define NUS_TX      "6E400003-B5A3-F393-E0A9-E50E24DCCA9E"   // la scheda notifica qui
BLECharacteristic *txChar = nullptr;
volatile bool bleCollegato = false;
String bleBuffer;                // riga in arrivo dal telefono
String bleComandoPronto;         // comando completo da eseguire nel loop
volatile bool bleHaComando = false;

class ServerCB : public BLEServerCallbacks {
  void onConnect(BLEServer *s) { bleCollegato = true; }
  void onDisconnect(BLEServer *s) {
    bleCollegato = false;
    BLEDevice::startAdvertising();   // torna visibile
  }
};

class RxCB : public BLECharacteristicCallbacks {
  void onWrite(BLECharacteristic *c) {
    // .c_str() funziona sia con il core 2.x (std::string) sia con il 3.x (String)
    String parte = String(c->getValue().c_str());
    for (size_t i = 0; i < parte.length(); i++) {
      char ch = parte[i];
      if (ch == '\n') {
        if (!bleHaComando) { bleComandoPronto = bleBuffer; bleHaComando = true; }
        bleBuffer = "";
      } else if (bleBuffer.length() < 1024) {
        bleBuffer += ch;
      }
    }
  }
};

// Invia una risposta via BLE a pezzi (l'MTU può essere piccolo), chiusa da '\n'
void bleInvia(const String &s) {
  if (!bleCollegato || !txChar) return;
  String msg = s + "\n";
  const size_t PEZZO = 100;
  for (size_t i = 0; i < msg.length(); i += PEZZO) {
    String p = msg.substring(i, i + PEZZO);
    txChar->setValue((uint8_t *)p.c_str(), p.length());
    txChar->notify();
    delay(8);
  }
}

// ---------- Uscite ----------
void scriviLed(bool acceso) {
  ledAcceso = acceso;
  digitalWrite(LED_PIN, (acceso ^ LED_ATTIVO_BASSO) ? HIGH : LOW);
}

bool inLista(int pin, const int *lista, size_t n) {
  for (size_t i = 0; i < n; i++) if (lista[i] == pin) return true;
  return false;
}

void tuttoSpento() {
  for (int p : PIN_USCITE) { digitalWrite(p, LOW); scadenzaPin[p] = 0; }
  scriviLed(false);
}

// ---------- Comandi ----------
void aggiungiStato(JsonDocument &r) {
  r["uptime_s"]   = millis() / 1000;
  r["temp_c"]     = temperatureRead();
  r["heap_libero"] = ESP.getFreeHeap();
  r["wifi"]       = WiFi.status() == WL_CONNECTED;
  if (WiFi.status() == WL_CONNECTED) {
    r["rete"] = WiFi.SSID();
    r["ip"]   = WiFi.localIP().toString();
    r["rssi"] = WiFi.RSSI();
  }
  r["mqtt"]      = mqtt.connected();
  r["bluetooth"] = (bool)bleCollegato;
  r["led"]       = ledAcceso;
  JsonObject c = r["cec"].to<JsonObject>();
  c["pin"] = CEC_PIN;
  c["indirizzo_logico"] = cec::indirizzoLogico();
  c["ingresso_hdmi"] = CEC_INGRESSO_HDMI;
  JsonArray accese = r["uscite_accese"].to<JsonArray>();
  for (int p : PIN_USCITE) {
    if (scadenzaPin[p]) {
      JsonObject o = accese.add<JsonObject>();
      o["pin"] = p;
      o["spegne_tra_s"] = (scadenzaPin[p] - millis()) / 1000;
    }
  }
}

// Comandi HDMI-CEC per la TV: accendi, standby, stato, ingresso (hdmi 1-4)
void comandoTV(JsonDocument &req, JsonDocument &res) {
  String azione = req["azione"] | "";
  res["azione"] = azione;
  cec::Esito e = cec::OK;
  if (azione == "accendi") {
    e = cec::accendiTV();
  } else if (azione == "standby") {
    e = cec::standbyTV();
  } else if (azione == "stato") {
    int s = cec::statoTV(e);
    if (e == cec::OK) {
      const char *nomi[] = {"accesa", "standby", "in accensione", "in spegnimento"};
      if (s >= 0 && s <= 3) res["tv"] = nomi[s];
      else res["tv"] = "nessuna risposta (la TV ha ricevuto la domanda ma non ha risposto)";
    }
  } else if (azione == "ingresso") {
    int hdmi = req["hdmi"] | 0;
    if (hdmi < 1 || hdmi > 4) { res["ok"] = false; res["errore"] = "hdmi deve essere 1, 2, 3 o 4"; return; }
    e = cec::ingressoTV(hdmi);
    res["hdmi"] = hdmi;
  } else {
    res["ok"] = false; res["errore"] = "azione tv sconosciuta: " + azione; return;
  }
  if (e != cec::OK) { res["ok"] = false; res["errore"] = cec::testoEsito(e); }
}

String esegui(const String &riga) {
  JsonDocument req, res;
  if (deserializeJson(req, riga)) {
    res["ok"] = false; res["errore"] = "JSON non valido";
  } else {
    res["id"] = req["id"] | "";
    String cmd = req["cmd"] | "";
    res["ok"] = true;
    if (cmd == "stato") {
      aggiungiStato(res);
    } else if (cmd == "led") {
      scriviLed(req["acceso"] | false);
      res["led"] = ledAcceso;
    } else if (cmd == "pin_scrivi") {
      int pin = req["pin"] | -1;
      int val = req["valore"] | 0;
      unsigned long d = req["durata_s"] | DURATA_DEFAULT_S;
      if (!inLista(pin, PIN_USCITE, sizeof(PIN_USCITE) / sizeof(int))) {
        res["ok"] = false; res["errore"] = "pin non consentito come uscita";
      } else {
        if (d < 1) d = 1;
        if (d > DURATA_MAX_S) d = DURATA_MAX_S;
        digitalWrite(pin, val ? HIGH : LOW);
        scadenzaPin[pin] = val ? millis() + d * 1000UL : 0;
        res["pin"] = pin; res["valore"] = val ? 1 : 0;
        if (val) res["spegne_tra_s"] = d;
      }
    } else if (cmd == "pin_leggi") {
      int pin = req["pin"] | -1;
      if (!inLista(pin, PIN_INGRESSI, sizeof(PIN_INGRESSI) / sizeof(int))) {
        res["ok"] = false; res["errore"] = "pin non consentito in lettura";
      } else {
        // Le uscite si leggono senza cambiarne la modalità
        if (!inLista(pin, PIN_USCITE, sizeof(PIN_USCITE) / sizeof(int)) || !scadenzaPin[pin])
          pinMode(pin, INPUT_PULLUP);
        res["pin"] = pin; res["valore"] = digitalRead(pin);
        if (!scadenzaPin[pin] && inLista(pin, PIN_USCITE, sizeof(PIN_USCITE) / sizeof(int))) {
          pinMode(pin, OUTPUT); digitalWrite(pin, LOW);   // torna uscita spenta
        }
      }
    } else if (cmd == "tutto_spento") {
      tuttoSpento();
    } else if (cmd == "tv") {
      comandoTV(req, res);
    } else {
      res["ok"] = false; res["errore"] = "comando sconosciuto: " + cmd;
    }
  }
  String out; serializeJson(res, out);
  Serial.print("-> "); Serial.println(out);
  return out;
}

// ---------- MQTT ----------
void suMessaggioMqtt(char *topic, byte *payload, unsigned int len) {
  String riga; riga.reserve(len);
  for (unsigned int i = 0; i < len; i++) riga += (char)payload[i];
  riga.trim();
  Serial.print("MQTT <- "); Serial.println(riga);
  String out = esegui(riga);
  mqtt.publish(topicRes.c_str(), out.c_str());
}

// ---------- Wi-Fi: ricerca senza fine, mai bloccante ----------
// Macchina a stati chiamata a ogni giro di loop(): ogni passo dura pochi microsecondi,
// quindi Bluetooth, HTTP e timeout delle uscite continuano a funzionare durante la ricerca.
enum FaseWifi { W_SCAN_AVVIA, W_SCAN_ATTESA, W_ATTESA_CONNESSIONE, W_COLLEGATO };
FaseWifi faseWifi = W_SCAN_AVVIA;
unsigned long tFaseWifi = 0;           // millis() di inizio della fase
unsigned long pausaScanMs = 0;         // attesa prima della prossima scansione
int candidati[8]; int nCandidati = 0, idxCandidato = 0;
int scanFalliti = 0;
uint32_t giroRicerca = 0;
volatile uint8_t ultimoMotivoDisconnessione = 0;

const unsigned long TIMEOUT_CONN_MS       = 15000;  // rete con password
const unsigned long TIMEOUT_CONN_EAP_MS   = 25000;  // eduroam: PEAP richiede più scambi
const unsigned long TIMEOUT_SCAN_MS       = 12000;
const unsigned long PAUSA_TRA_GIRI_MS     = 3000;   // dopo aver provato tutte le reti
const unsigned long PAUSA_NESSUNA_RETE_MS = 5000;   // nessuna rete nota in vista

void suEventoWifi(WiFiEvent_t ev, WiFiEventInfo_t info) {
  if (ev == ARDUINO_EVENT_WIFI_STA_DISCONNECTED)
    ultimoMotivoDisconnessione = info.wifi_sta_disconnected.reason;
}

void provaRete(int i) {
  reteCorrente = i;
  const Rete &r = RETI[i];
  WiFi.disconnect();
#ifdef EDUROAM_USER
  if (r.enterprise) {
    // PEAP/MSCHAPv2 come da guida Iuav; il certificato del server viene verificato con la CA USERTrust.
    // Senza Wi-Fi l'orologio della scheda è fermo al 1970: si salta il controllo delle date
    // del certificato (la firma della CA resta verificata).
    esp_wifi_sta_wpa2_ent_set_disable_time_check(true);
    // La CA si passa qui, con la lunghezza che include il '\0' finale: mbedTLS riconosce
    // un PEM solo così. WiFi.begin() del core 2.0.x usa strlen() senza +1, il certificato
    // non viene letto e il server RADIUS viene sempre rifiutato (motivo 1 dopo ~4 s).
    esp_wifi_sta_wpa2_ent_set_ca_cert((const unsigned char *)EDUROAM_CA, strlen(EDUROAM_CA) + 1);
    WiFi.begin(r.ssid, WPA2_AUTH_PEAP, EDUROAM_USER, EDUROAM_USER, r.pass, NULL);
  } else
#endif
  {
    // Il core 2.0.x lascia attiva la modalità Enterprise dopo un tentativo su eduroam:
    // senza questa riga le reti di casa e hotspot fallirebbero per sempre.
    esp_wifi_sta_wpa2_ent_disable();
    WiFi.begin(r.ssid, r.pass);
  }
  tFaseWifi = millis();
  faseWifi = W_ATTESA_CONNESSIONE;
  Serial.printf("Wi-Fi: provo \"%s\" (%d/%d)...\n", r.ssid, idxCandidato + 1, nCandidati);
}

void nuovaScansioneTra(unsigned long ms) {
  pausaScanMs = ms;
  tFaseWifi = millis();
  faseWifi = W_SCAN_AVVIA;
}

void gestisciWifi() {
  unsigned long ora = millis();
  bool collegato = WiFi.status() == WL_CONNECTED;

  switch (faseWifi) {
    case W_COLLEGATO:
      if (!collegato) {
        uint8_t m = ultimoMotivoDisconnessione;
        Serial.printf("Wi-Fi: perso il collegamento a \"%s\" (motivo %u %s): riprendo la ricerca\n",
                      RETI[reteCorrente].ssid, m, WiFi.disconnectReasonName((wifi_err_reason_t)m));
        giroRicerca = 0;
        nuovaScansioneTra(500);
      }
      return;

    case W_SCAN_AVVIA: {
      if (ora - tFaseWifi < pausaScanMs) return;
      WiFi.disconnect();            // ferma un eventuale tentativo in corso, altrimenti la scansione fallisce
      WiFi.scanDelete();
      int16_t r = WiFi.scanNetworks(true);   // asincrona: il risultato arriva in W_SCAN_ATTESA
      if (r == WIFI_SCAN_FAILED) {
        if (++scanFalliti < 3) { nuovaScansioneTra(1000); return; }
        // La scansione non parte: prova comunque tutte le reti alla cieca
        Serial.println("Wi-Fi: scansione non disponibile, provo tutte le reti note");
        scanFalliti = 0;
        nCandidati = 0;
        for (int i = 0; i < N_RETI && nCandidati < 8; i++) candidati[nCandidati++] = i;
        idxCandidato = 0;
        provaRete(candidati[0]);
        return;
      }
      scanFalliti = 0;
      giroRicerca++;
      Serial.printf("Wi-Fi: ricerca reti (giro %lu)...\n", (unsigned long)giroRicerca);
      tFaseWifi = ora;
      faseWifi = W_SCAN_ATTESA;
      return;
    }

    case W_SCAN_ATTESA: {
      int16_t n = WiFi.scanComplete();
      if (n == WIFI_SCAN_RUNNING && ora - tFaseWifi < TIMEOUT_SCAN_MS) return;
      nCandidati = 0;
      if (n >= 0) {
        Serial.printf("Wi-Fi: %d reti viste\n", n);
        for (int k = 0; k < n && k < 20; k++)
          Serial.printf("   %4d dBm  can %2d  %s\n", WiFi.RSSI(k), WiFi.channel(k), WiFi.SSID(k).c_str());
        // Reti note visibili, nell'ordine di preferenza di RETI[]
        for (int i = 0; i < N_RETI && nCandidati < 8; i++)
          for (int k = 0; k < n; k++)
            if (WiFi.SSID(k) == RETI[i].ssid) { candidati[nCandidati++] = i; break; }
      } else {
        Serial.println("Wi-Fi: scansione fallita o scaduta");
      }
      WiFi.scanDelete();
      if (nCandidati == 0) {
        // Ogni 5 giri senza reti note in vista prova comunque tutte le reti alla cieca
        // (es. hotspot appena acceso, non ancora comparso nella scansione)
        if (giroRicerca % 5 == 0) {
          Serial.println("Wi-Fi: nessuna rete nota in vista, provo comunque tutte");
          for (int i = 0; i < N_RETI && nCandidati < 8; i++) candidati[nCandidati++] = i;
        } else {
          Serial.println("Wi-Fi: nessuna rete nota in vista, nuova ricerca tra 5 s");
          nuovaScansioneTra(PAUSA_NESSUNA_RETE_MS);
          return;
        }
      }
      idxCandidato = 0;
      provaRete(candidati[0]);
      return;
    }

    case W_ATTESA_CONNESSIONE: {
      if (collegato) {
        faseWifi = W_COLLEGATO;
        Serial.printf("Wi-Fi collegato a \"%s\", IP: %s, RSSI %d dBm\n",
                      WiFi.SSID().c_str(), WiFi.localIP().toString().c_str(), WiFi.RSSI());
        return;
      }
      unsigned long timeout = RETI[reteCorrente].enterprise ? TIMEOUT_CONN_EAP_MS : TIMEOUT_CONN_MS;
      if (ora - tFaseWifi < timeout) return;
      uint8_t m = ultimoMotivoDisconnessione;
      Serial.printf("Wi-Fi: \"%s\" non risponde (motivo %u %s)\n", RETI[reteCorrente].ssid,
                    m, m ? WiFi.disconnectReasonName((wifi_err_reason_t)m) : "-");
      ultimoMotivoDisconnessione = 0;
      if (++idxCandidato < nCandidati) provaRete(candidati[idxCandidato]);
      else nuovaScansioneTra(PAUSA_TRA_GIRI_MS);      // ricomincia da capo, all'infinito
      return;
    }
  }
}

void gestisciRete() {
  unsigned long ora = millis();
  gestisciWifi();
  if (faseWifi != W_COLLEGATO || WiFi.status() != WL_CONNECTED) return;
  if (!MQTT_ATTIVO) return;
  if (!mqtt.connected() && ora - ultimoTentativoMqtt > 10000) {
    ultimoTentativoMqtt = ora;
    String id = String(NOME_SCHEDA) + "-" + String((uint32_t)ESP.getEfuseMac(), HEX);
    Serial.print("MQTT: connessione a "); Serial.println(MQTT_HOST);
    if (mqtt.connect(id.c_str(), MQTT_USER, MQTT_PASSWORD)) {
      mqtt.subscribe(topicCmd.c_str());
      Serial.println("MQTT: collegato");
    } else {
      Serial.print("MQTT: errore "); Serial.println(mqtt.state());
    }
  }
  mqtt.loop();
}


// ---------- Ponte Cloudflare (Claude da ovunque, Mac spento) ----------
#ifdef PONTE_URL
WiFiClientSecure tlsPonte;
HTTPClient httpPonte;
unsigned long ultimoPoll = 0;
// Ogni quanto la scheda chiede i comandi al ponte. Sull'hotspot del telefono
// si interroga più di rado per consumare meno dati mobili (vedi guida).
#ifndef PONTE_POLL_MS
#define PONTE_POLL_MS 2000
#endif
#ifndef PONTE_POLL_HOTSPOT_MS
#define PONTE_POLL_HOTSPOT_MS 5000
#endif

void gestisciPonte() {
  if (WiFi.status() != WL_CONNECTED) return;
  unsigned long intervallo = PONTE_POLL_MS;
#ifdef WIFI2_SSID
  if (reteCorrente == 1) intervallo = PONTE_POLL_HOTSPOT_MS;   // collegata all'hotspot
#endif
  if (millis() - ultimoPoll < intervallo) return;
  ultimoPoll = millis();
  httpPonte.setReuse(true);                      // tiene aperta la connessione TLS
  httpPonte.setTimeout(5000);
  if (!httpPonte.begin(tlsPonte, String(PONTE_URL) + "/scheda/prossimo")) return;
  httpPonte.addHeader("X-Token", DEVICE_TOKEN);
  int code = httpPonte.GET();
  if (code != 200) {
    if (code != 204) Serial.printf("Ponte: risposta %d\n", code);
    httpPonte.end();
    return;
  }
  String body = httpPonte.getString();
  httpPonte.end();

  JsonDocument c;
  if (deserializeJson(c, body)) return;
  long id = c["id"] | -1;
  String riga = c["riga"] | "";
  Serial.print("Ponte <- "); Serial.println(riga);
  JsonDocument r;
  r["id"] = id;
  r["risposta"] = esegui(riga);
  String out; serializeJson(r, out);

  if (!httpPonte.begin(tlsPonte, String(PONTE_URL) + "/scheda/risultato")) return;
  httpPonte.addHeader("X-Token", DEVICE_TOKEN);
  httpPonte.addHeader("Content-Type", "application/json");
  int pc = httpPonte.POST(out);
  if (pc != 200) Serial.printf("Ponte: invio risultato fallito (%d)\n", pc);
  httpPonte.end();
}
#else
void gestisciPonte() {}
#endif

// ---------- Pagina di stato in rete locale ----------
// Pagina con pulsanti: http://IP/ da Safari nella rete di casa (senza Claude, senza Mac)
const char PAGINA[] PROGMEM = R"HTML(<!DOCTYPE html><html lang="it"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<meta name="apple-mobile-web-app-capable" content="yes"><title>MEC_ESP32</title>
<style>body{font:16px -apple-system,system-ui,sans-serif;margin:16px;max-width:520px}
h1{font-size:20px}button{font:inherit;padding:12px 14px;margin:4px;border-radius:12px;border:1px solid #ccc;background:#fff}
button.on{background:#2f7d4f;color:#fff;border-color:#2f7d4f}.row{display:flex;flex-wrap:wrap;align-items:center;gap:4px;margin:8px 0}
.lbl{width:80px;color:#666}pre{font-size:12px;background:#f3f3f0;padding:8px;border-radius:8px;white-space:pre-wrap}
select{font:inherit;padding:8px;border-radius:8px}</style></head><body>
<h1>MEC_ESP32</h1>
<div class="row"><span class="lbl">LED</span><button id="ledOn" onclick="cmd({cmd:'led',acceso:true})">Accendi</button><button onclick="cmd({cmd:'led',acceso:false})">Spegni</button></div>
<div class="row"><span class="lbl">TV</span><button onclick="cmd({cmd:'tv',azione:'accendi'})">Accendi</button><button onclick="cmd({cmd:'tv',azione:'standby'})">Standby</button><button onclick="cmd({cmd:'tv',azione:'stato'})">Stato</button></div>
<div class="row"><span class="lbl">Durata</span><select id="dur"><option>5</option><option selected>10</option><option>30</option><option>60</option><option>300</option></select> s</div>
<div id="pins"></div>
<div class="row"><button onclick="cmd({cmd:'tutto_spento'})">Spegni tutto</button><button onclick="stato()">Aggiorna</button></div>
<pre id="out">...</pre>
<script>
const PINS=[3,5,6,7,10];
document.getElementById('pins').innerHTML=PINS.map(p=>`<div class="row"><span class="lbl">GPIO ${p}</span><button id="p${p}" onclick="pin(${p})">Accendi</button><button onclick="cmd({cmd:'pin_scrivi',pin:${p},valore:0})">Spegni</button></div>`).join('');
function pin(p){const d=+document.getElementById('dur').value;if(confirm(`Accendere GPIO ${p} per ${d} s?`))cmd({cmd:'pin_scrivi',pin:p,valore:1,durata_s:d});}
let ultimoCmd=0;
async function cmd(c){c.id='web';ultimoCmd=Date.now();try{const r=await fetch('/cmd',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(c)});show(await r.json());}catch(e){show({ok:false,errore:e.message});}setTimeout(stato,300);}
async function stato(){try{const s=await(await fetch('/stato')).json();if(Date.now()-ultimoCmd>5000)show(s);document.getElementById('ledOn').classList.toggle('on',s.led);
PINS.forEach(p=>document.getElementById('p'+p).classList.toggle('on',(s.uscite_accese||[]).some(u=>u.pin==p)));}catch(e){}}
function show(o){document.getElementById('out').textContent=JSON.stringify(o,null,1);}
stato();setInterval(stato,3000);
</script></body></html>)HTML";

void handleRoot() { server.send_P(200, "text/html", PAGINA); }

void handleStato() {
  JsonDocument r; aggiungiStato(r);
  String out; serializeJson(r, out);
  server.send(200, "application/json", out);
}

// POST /cmd con lo stesso JSON di Bluetooth e MQTT: lo usa il server MCP sul Mac
// (Claude Desktop). Solo rete di casa: non esporre questa porta su internet.
void handleCmd() {
  if (server.method() != HTTP_POST || !server.hasArg("plain")) {
    server.send(400, "application/json", "{\"ok\":false,\"errore\":\"serve POST con JSON\"}");
    return;
  }
  String riga = server.arg("plain");
  Serial.print("HTTP <- "); Serial.println(riga);
  server.send(200, "application/json", esegui(riga));
}

void setup() {
  Serial.begin(115200);
  delay(1500);
  Serial.println("\nAvvio MEC_ESP32_CLAUDE...");

  pinMode(LED_PIN, OUTPUT); scriviLed(false);
  for (int p : PIN_USCITE) { pinMode(p, OUTPUT); digitalWrite(p, LOW); }
  cec::avvia();   // linea HDMI-CEC verso la TV

  // Bluetooth LE
  BLEDevice::init(NOME_SCHEDA);
  BLEDevice::setMTU(185);
  BLEServer *srv = BLEDevice::createServer();
  srv->setCallbacks(new ServerCB());
  BLEService *svc = srv->createService(NUS_SERVICE);
  txChar = svc->createCharacteristic(NUS_TX, BLECharacteristic::PROPERTY_NOTIFY);
  txChar->addDescriptor(new BLE2902());
  BLECharacteristic *rx = svc->createCharacteristic(
      NUS_RX, BLECharacteristic::PROPERTY_WRITE | BLECharacteristic::PROPERTY_WRITE_NR);
  rx->setCallbacks(new RxCB());
  svc->start();
  BLEAdvertising *adv = BLEDevice::getAdvertising();
  adv->addServiceUUID(NUS_SERVICE);
  adv->setScanResponse(true);
  BLEDevice::startAdvertising();
  Serial.println("Bluetooth LE attivo: " NOME_SCHEDA);

  // Wi-Fi + MQTT con TLS
  WiFi.persistent(false);        // non riscrivere la flash a ogni tentativo
  WiFi.mode(WIFI_STA);
  WiFi.setHostname(NOME_SCHEDA);
  WiFi.setAutoReconnect(false);  // la riconnessione la gestisce gestisciWifi(), che ruota tra le reti
  WiFi.onEvent(suEventoWifi);
  tls.setCACert(ROOT_CA);
  mqtt.setServer(MQTT_HOST, MQTT_PORT);
  mqtt.setBufferSize(1024);
  mqtt.setKeepAlive(30);
  mqtt.setCallback(suMessaggioMqtt);

  if (!MQTT_ATTIVO) Serial.println("MQTT: disattivato (host segnaposto in secrets.h)");
#ifdef PONTE_URL
  tlsPonte.setCACert(PONTE_CA);
  Serial.println("Ponte Cloudflare: attivo (" PONTE_URL ")");
#endif
  server.on("/", handleRoot);
  server.on("/stato", handleStato);
  server.on("/cmd", handleCmd);
  server.begin();
}

void loop() {
  // Comando arrivato via Bluetooth
  if (bleHaComando) {
    String riga = bleComandoPronto;
    bleHaComando = false;
    Serial.print("BLE <- "); Serial.println(riga);
    bleInvia(esegui(riga));
  }

  // Spegnimento automatico delle uscite
  unsigned long ora = millis();
  for (int p : PIN_USCITE) {
    if (scadenzaPin[p] && (long)(ora - scadenzaPin[p]) >= 0) {
      digitalWrite(p, LOW); scadenzaPin[p] = 0;
      Serial.printf("Uscita %d spenta (timeout)\n", p);
    }
  }

  gestisciRete();
  gestisciPonte();
  server.handleClient();
}
