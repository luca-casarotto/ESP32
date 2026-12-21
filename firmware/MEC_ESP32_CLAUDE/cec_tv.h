/*
  cec_tv.h - HDMI-CEC minimo per comandare una TV (Samsung Anynet+) dall'ESP32-C3.

  Nessuna libreria esterna: il bus CEC è una sola linea open-drain a 3,3 V con
  pull-up nella TV, e i tempi (millisecondi) si gestiscono con micros().
  Riferimento dei tempi e dei codici: specifica HDMI 1.4, supplemento CEC
  (start bit 3,7/4,5 ms; bit 0 = 1,5/2,4 ms; bit 1 = 0,6/2,4 ms; lettura a 1,05 ms).

  Collegamento (vedi guide/TV_SAMSUNG_CEC.md):
    HDMI pin 13 (CEC)        -> GPIO CEC_PIN (default 4), diretto
    HDMI pin 17 (massa CEC)  -> GND della scheda
    HDMI pin 18 (+5 V)       -> 5V della scheda (alcune TV ignorano un ingresso senza +5 V)

  Comandi usati:
    0x04 Image View On          -> accende la TV
    0x36 Standby                -> mette la TV in standby
    0x8F Give Device Power Status, risposta 0x90 Report Power Status -> stato
    0x86 Set Stream Path (broadcast) -> sceglie l'ingresso HDMI [da verificare su Samsung 2011]

  Le funzioni bloccano il loop per pochi decimi di secondo al massimo
  (una trasmissione dura 30-60 ms, l'attesa della risposta allo stato fino a 1 s).
*/
#pragma once
#include <Arduino.h>

#ifndef CEC_PIN
#define CEC_PIN 4
#endif
#ifndef CEC_INGRESSO_HDMI
#define CEC_INGRESSO_HDMI 1     // ingresso HDMI della TV in cui è infilato l'adattatore
#endif

namespace cec {

const uint8_t TV = 0x0;
const uint8_t BROADCAST = 0xF;
const uint8_t NON_REGISTRATO = 0xF;

enum Esito : uint8_t { OK = 0, NESSUN_ACK, LINEA_OCCUPATA, ARBITRAGGIO_PERSO };

inline const char *testoEsito(Esito e) {
  switch (e) {
    case OK:                return "ok";
    case NESSUN_ACK:        return "la TV non ha confermato (spenta dalla presa, Anynet+ disattivato o filo CEC scollegato?)";
    case LINEA_OCCUPATA:    return "linea CEC sempre bassa (collegamento sbagliato o in corto?)";
    case ARBITRAGGIO_PERSO: return "un altro apparecchio stava trasmettendo, riprova";
  }
  return "?";
}

static uint8_t mioIndirizzo = NON_REGISTRATO;      // indirizzo logico (4, 8 o 11 = lettore)
static const uint16_t indirizzoFisico = (uint16_t)CEC_INGRESSO_HDMI << 12;  // es. 1.0.0.0
static bool registrato = false;

// ---------- Livello fisico ----------
inline bool linea()     { return digitalRead(CEC_PIN) == HIGH; }
inline void tiraGiu()   { digitalWrite(CEC_PIN, LOW); }
inline void rilascia()  { digitalWrite(CEC_PIN, HIGH); }   // open-drain: HIGH = linea libera
inline void finoA(uint32_t t) { while ((int32_t)(micros() - t) < 0) { } }

inline void avvia() {
  // Open-drain con pull-up interno: se la TV non è collegata la linea resta alta
  pinMode(CEC_PIN, OUTPUT_OPEN_DRAIN | PULLUP);
  rilascia();
}

// Attende che la linea resti alta per 'periodi' bit (2,4 ms l'uno)
inline bool attendiLineaLibera(uint8_t periodi, uint32_t timeoutMs = 300) {
  uint32_t inizio = millis();
  uint32_t altaDa = micros();
  while (millis() - inizio < timeoutMs) {
    if (!linea()) altaDa = micros();
    else if (micros() - altaDa >= periodi * 2400UL) return true;
  }
  return false;
}

// Trasmette un bit che inizia all'istante t (µs). Restituisce il livello letto
// a 1,05 ms (serve per l'ACK e per l'arbitraggio quando si trasmette un 1).
inline bool inviaBit(uint32_t t, bool uno) {
  finoA(t);
  tiraGiu();
  bool letto;
  if (uno) {
    finoA(t + 600);  rilascia();
    finoA(t + 1050); letto = linea();
  } else {
    finoA(t + 1500); rilascia();
    letto = false;
  }
  return letto;
}

// Un tentativo di trasmissione. n = byte dopo l'intestazione (0 = messaggio di polling)
inline Esito inviaUnaVolta(uint8_t dest, const uint8_t *dati, uint8_t n, uint8_t periodiLiberi) {
  if (!attendiLineaLibera(periodiLiberi)) return LINEA_OCCUPATA;
  uint8_t blocchi[16];
  blocchi[0] = (uint8_t)((mioIndirizzo << 4) | (dest & 0x0F));
  for (uint8_t i = 0; i < n && i < 15; i++) blocchi[i + 1] = dati[i];
  uint8_t totale = n + 1;

  uint32_t t = micros() + 50;
  // Start bit
  finoA(t); tiraGiu();
  finoA(t + 3700); rilascia();
  t += 4500;

  for (uint8_t b = 0; b < totale; b++) {
    for (int8_t k = 7; k >= 0; k--) {
      bool uno = (blocchi[b] >> k) & 1;
      bool letto = inviaBit(t, uno);
      // Arbitraggio: durante i 4 bit dell'iniziatore, se mandiamo 1 e leggiamo 0 abbiamo perso
      if (b == 0 && k >= 4 && uno && !letto) { rilascia(); return ARBITRAGGIO_PERSO; }
      t += 2400;
    }
    inviaBit(t, b == totale - 1);   // EOM: 1 sull'ultimo blocco
    t += 2400;
    bool ackLetto = inviaBit(t, true);   // ACK: noi mandiamo 1, il destinatario tira a 0
    t += 2400;
    bool confermato = (dest == BROADCAST) ? ackLetto : !ackLetto;
    if (!confermato) { finoA(t); return NESSUN_ACK; }
  }
  finoA(t);
  return OK;
}

// Trasmette con fino a 3 tentativi (la specifica ne consente fino a 5)
inline Esito invia(uint8_t dest, const uint8_t *dati, uint8_t n) {
  Esito e = NESSUN_ACK;
  for (uint8_t tentativo = 0; tentativo < 3; tentativo++) {
    e = inviaUnaVolta(dest, dati, n, tentativo == 0 ? 7 : 3);
    if (e == OK || e == LINEA_OCCUPATA) break;
    delay(5);
  }
  return e;
}

// Ascolta il bus fino a timeoutMs e restituisce il primo messaggio completo
// (intestazione compresa, in buf) oppure 0. Conferma (ACK) i messaggi diretti a noi.
inline int ricevi(uint8_t *buf, uint8_t max, uint32_t timeoutMs) {
  uint32_t inizio = millis();
  while (millis() - inizio < timeoutMs) {
    if (linea()) continue;
    // Fronte di discesa: è uno start bit (basso per 3,5-3,9 ms)?
    uint32_t t0 = micros();
    while (!linea() && micros() - t0 < 5000) { }
    uint32_t durata = micros() - t0;
    if (durata < 3400 || durata > 4000) {
      while (!linea() && millis() - inizio < timeoutMs) { }
      continue;
    }
    int n = 0;
    bool perNoi = false;
    bool rotto = false;
    while (!rotto) {
      uint8_t valore = 0;
      bool eom = false;
      for (uint8_t bit = 0; bit < 10 && !rotto; bit++) {   // 8 dati + EOM + ACK
        uint32_t attesa = micros();
        while (linea()) { if (micros() - attesa > 3000) { rotto = true; break; } }
        if (rotto) break;
        uint32_t tb = micros();
        if (bit == 9) {                       // ACK
          if (perNoi) { tiraGiu(); finoA(tb + 1500); rilascia(); }
        } else {
          finoA(tb + 1050);
          bool uno = linea();
          if (bit < 8) valore = (uint8_t)((valore << 1) | (uno ? 1 : 0));
          else eom = uno;
        }
        while (!linea()) { if (micros() - tb > 4000) { rotto = true; break; } }
      }
      if (rotto) break;
      if (n == 0) perNoi = (mioIndirizzo != NON_REGISTRATO) && ((valore & 0x0F) == mioIndirizzo);
      if (n < max) buf[n++] = valore;
      if (eom) return n;
    }
  }
  return 0;
}

// Sceglie un indirizzo logico libero da "lettore" (4, 8, 11) con il messaggio di polling
// e annuncia l'indirizzo fisico. Se sono tutti occupati usa 15 (non registrato).
inline bool registra() {
  if (registrato) return true;
  const uint8_t candidati[] = {4, 8, 11};
  for (uint8_t c : candidati) {
    mioIndirizzo = c;
    Esito e = inviaUnaVolta(c, nullptr, 0, 7);
    if (e == NESSUN_ACK) { registrato = true; break; }   // nessuno risponde: è libero
    if (e == LINEA_OCCUPATA) { mioIndirizzo = NON_REGISTRATO; return false; }
  }
  if (!registrato) { mioIndirizzo = NON_REGISTRATO; registrato = true; }
  // Report Physical Address: indirizzo fisico + tipo di apparecchio 4 (lettore)
  uint8_t msg[] = {0x84, (uint8_t)(indirizzoFisico >> 8), (uint8_t)(indirizzoFisico & 0xFF), 0x04};
  invia(BROADCAST, msg, sizeof(msg));
  return true;
}

// ---------- Comandi per la TV ----------
inline Esito accendiTV() {
  registra();
  uint8_t msg[] = {0x04};               // Image View On
  return invia(TV, msg, 1);
}

inline Esito standbyTV() {
  registra();
  uint8_t msg[] = {0x36};               // Standby
  return invia(TV, msg, 1);
}

// Restituisce 0 accesa, 1 standby, 2 in accensione, 3 in spegnimento, -1 nessuna risposta
inline int statoTV(Esito &esito) {
  registra();
  uint8_t msg[] = {0x8F};               // Give Device Power Status
  esito = invia(TV, msg, 1);
  if (esito != OK) return -1;
  uint8_t buf[16];
  uint32_t inizio = millis();
  while (millis() - inizio < 1000) {
    int n = ricevi(buf, sizeof(buf), 1000 - (millis() - inizio));
    if (n >= 3 && (buf[0] >> 4) == TV && buf[1] == 0x90) return buf[2];   // Report Power Status
  }
  return -1;
}

// Passa all'ingresso HDMI numero 'hdmi' (1-4) con Set Stream Path [da verificare]
inline Esito ingressoTV(uint8_t hdmi) {
  registra();
  uint8_t msg[] = {0x86, (uint8_t)(hdmi << 4), 0x00};
  return invia(BROADCAST, msg, sizeof(msg));
}

inline uint8_t indirizzoLogico() { return mioIndirizzo; }
inline uint16_t fisico() { return indirizzoFisico; }

}  // namespace cec
