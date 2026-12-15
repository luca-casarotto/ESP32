/*
  MEC_ESP32_AP - ESP32-C3 come access point Wi-Fi con pagina di stato.
  Core: Arduino-ESP32 3.x (Espressif). Scheda: ESP32C3 Dev Module,
  Partition Scheme: Huge APP (Wi-Fi + Bluetooth non stanno nella partizione di default).
  Anche il Bluetooth LE si annuncia come MEC_ESP32.
  Il telefono si collega alla rete MEC_ESP32 e apre http://192.168.4.1
*/
#include <WiFi.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <BLEDevice.h>     // Bluetooth LE (incluso nel core esp32)
#include <BLEServer.h>
#include "secrets.h"

const byte DNS_PORT = 53;
IPAddress apIP(192, 168, 4, 1);      // IP della scheda nella sua rete
IPAddress subnet(255, 255, 255, 0);

WebServer server(80);
DNSServer dns;                       // rimanda ogni nome a 192.168.4.1 (portale)

// Pagina di stato: si aggiorna da sola ogni 5 s
void handleRoot() {
  unsigned long s = millis() / 1000;
  String html =
    "<!DOCTYPE html><html lang='it'><head><meta charset='utf-8'>"
    "<meta name='viewport' content='width=device-width,initial-scale=1'>"
    "<meta http-equiv='refresh' content='5'>"
    "<title>MEC_ESP32</title>"
    "<style>body{font-family:system-ui,sans-serif;margin:24px;}"
    "td{padding:6px 12px;border-bottom:1px solid #ddd;}</style></head><body>"
    "<h1>MEC_ESP32</h1><table>";
  html += "<tr><td>Acceso da</td><td>" + String(s / 3600) + " h " +
          String((s / 60) % 60) + " min " + String(s % 60) + " s</td></tr>";
  html += "<tr><td>Dispositivi collegati</td><td>" +
          String(WiFi.softAPgetStationNum()) + "</td></tr>";
  html += "<tr><td>Memoria libera</td><td>" +
          String(ESP.getFreeHeap() / 1024) + " kB</td></tr>";
  html += "<tr><td>Temperatura chip</td><td>" +
          String(temperatureRead(), 1) + " &deg;C</td></tr>";
  html += "<tr><td>MAC</td><td>" + WiFi.softAPmacAddress() + "</td></tr>";
  html += "</table><p><a href='/stato'>Stato in JSON</a></p></body></html>";
  server.send(200, "text/html", html);
}

// Stesso stato in JSON (utile più avanti per il server MCP)
void handleStato() {
  String json = "{";
  json += "\"uptime_s\":" + String(millis() / 1000) + ",";
  json += "\"client\":" + String(WiFi.softAPgetStationNum()) + ",";
  json += "\"heap_libero\":" + String(ESP.getFreeHeap()) + ",";
  json += "\"temp_c\":" + String(temperatureRead(), 1);
  json += "}";
  server.send(200, "application/json", json);
}

// Qualsiasi altro indirizzo -> pagina principale (fa comparire il portale sul telefono)
void handleNotFound() {
  server.sendHeader("Location", "http://192.168.4.1/", true);
  server.send(302, "text/plain", "");
}

void setup() {
  Serial.begin(115200);
  delay(1500);                       // tempo per aprire il monitor seriale (USB nativa)
  Serial.println("\nAvvio MEC_ESP32...");

  WiFi.mode(WIFI_AP);
  WiFi.softAPConfig(apIP, apIP, subnet);
  // canale 6, rete visibile, max 4 client
  if (!WiFi.softAP(AP_SSID, AP_PASSWORD, 6, 0, 4)) {
    Serial.println("ERRORE: access point non avviato (password < 8 caratteri?)");
  }
  // Alcune SuperMini hanno l'antenna poco riuscita: potenza ridotta = rete più stabile
  WiFi.setTxPower(WIFI_POWER_8_5dBm);

  dns.start(DNS_PORT, "*", apIP);
  server.on("/", handleRoot);
  server.on("/stato", handleStato);
  server.onNotFound(handleNotFound);
  server.begin();

  // Bluetooth LE: la scheda si annuncia con lo stesso nome della rete Wi-Fi
  BLEDevice::init(AP_SSID);
  BLEDevice::createServer();
  BLEAdvertising *adv = BLEDevice::getAdvertising();
  adv->setScanResponse(true);        // il nome viaggia anche nella scan response
  BLEDevice::startAdvertising();
  Serial.println("Bluetooth LE attivo: MEC_ESP32");

  Serial.print("Rete: "); Serial.println(AP_SSID);
  Serial.print("Apri dal telefono: http://"); Serial.println(WiFi.softAPIP());
}

void loop() {
  dns.processNextRequest();
  server.handleClient();
}
