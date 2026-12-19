"""
Server MCP per la scheda ESP32-C3 "MEC_ESP32" (firmware MEC_ESP32_CLAUDE).

Claude Desktop lo avvia sul Mac e lo usa come strumenti: il server parla con la
scheda via HTTP nella rete di casa (POST http://IP/cmd). Nessuna chiave API:
funziona con l'abbonamento Claude.

Richiede Python >= 3.10 e il pacchetto `mcp` 2.x (pip install "mcp>=2,<3").
Indirizzo della scheda: variabile d'ambiente ESP32_URL (default http://192.168.1.51).
"""
import json
import os
import urllib.error
import urllib.request
from typing import Literal

from mcp.server.mcpserver import MCPServer
from mcp.types import ToolAnnotations

ESP32_URL = os.environ.get("ESP32_URL", "http://192.168.1.51").rstrip("/")
TIMEOUT_S = 6

server = MCPServer("esp32")


def _comando(cmd: str, **args) -> dict:
    """Manda un comando JSON alla scheda e restituisce la sua risposta."""
    body = json.dumps({"id": "mcp", "cmd": cmd, **args}).encode()
    req = urllib.request.Request(
        f"{ESP32_URL}/cmd", data=body, headers={"Content-Type": "application/json"}, method="POST"
    )
    try:
        with urllib.request.urlopen(req, timeout=TIMEOUT_S) as r:
            return json.loads(r.read().decode())
    except urllib.error.URLError as e:
        return {"ok": False, "errore": f"scheda non raggiungibile su {ESP32_URL}: {e.reason}"}
    except (TimeoutError, json.JSONDecodeError) as e:
        return {"ok": False, "errore": f"risposta non valida dalla scheda: {e}"}


@server.tool(annotations=ToolAnnotations(readOnlyHint=True))
def esp32_stato() -> dict:
    """Legge lo stato della scheda ESP32-C3: tempo di accensione, temperatura del chip,
    memoria libera, Wi-Fi (IP, segnale), MQTT, Bluetooth, LED e uscite accese con i secondi
    mancanti allo spegnimento automatico."""
    return _comando("stato")


@server.tool()
def esp32_led(acceso: bool) -> dict:
    """Accende (acceso=true) o spegne (acceso=false) il LED di bordo della scheda."""
    return _comando("led", acceso=acceso)


@server.tool(annotations=ToolAnnotations(destructiveHint=True))
def esp32_pin_scrivi(pin: Literal[3, 5, 6, 7, 10], valore: Literal[0, 1], durata_s: int = 10) -> dict:
    """Porta un'uscita digitale (GPIO 3, 5, 6, 7 o 10, logica 3,3 V) a 1 o a 0.
    Un'uscita a 1 torna a 0 da sola dopo durata_s secondi (1-300, default 10).
    Usala solo per ciò che l'utente ha chiesto esplicitamente."""
    durata_s = max(1, min(300, int(durata_s)))
    return _comando("pin_scrivi", pin=pin, valore=valore, durata_s=durata_s)


@server.tool(annotations=ToolAnnotations(readOnlyHint=True))
def esp32_pin_leggi(pin: Literal[0, 1, 3, 5, 6, 7, 10]) -> dict:
    """Legge il livello di un pin. Gli ingressi liberi hanno il pull-up:
    1 = aperto, 0 = collegato a GND."""
    return _comando("pin_leggi", pin=pin)


@server.tool()
def esp32_tutto_spento() -> dict:
    """Spegne subito il LED e tutte le uscite della scheda."""
    return _comando("tutto_spento")


# ---------- TV Samsung via HDMI-CEC (la scheda è collegata a un ingresso HDMI della TV) ----------

@server.tool()
def tv_accendi() -> dict:
    """Accende la TV Samsung del soggiorno di Luca (UE40D5000) via HDMI-CEC."""
    return _comando("tv", azione="accendi")


@server.tool()
def tv_standby() -> dict:
    """Mette in standby la TV Samsung di Luca via HDMI-CEC."""
    return _comando("tv", azione="standby")


@server.tool(annotations=ToolAnnotations(readOnlyHint=True))
def tv_stato() -> dict:
    """Chiede alla TV Samsung, via HDMI-CEC, se è accesa o in standby."""
    return _comando("tv", azione="stato")


@server.tool()
def tv_ingresso(hdmi: Literal[1, 2, 3, 4]) -> dict:
    """Chiede alla TV Samsung di passare all'ingresso HDMI indicato (1-4).
    Su questo modello potrebbe non funzionare: in quel caso la TV ignora il comando."""
    return _comando("tv", azione="ingresso", hdmi=hdmi)


if __name__ == "__main__":
    server.run()  # stdio: lo avvia Claude Desktop
