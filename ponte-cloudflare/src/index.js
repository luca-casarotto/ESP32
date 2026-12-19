/*
  Ponte Claude ↔ ESP32-C3 "MEC_ESP32" su Cloudflare Workers + D1 (piano gratuito).

  - /mcp          server MCP remoto (Streamable HTTP, senza stato) per il connettore
                  personalizzato di Claude. Richiede "Authorization: Bearer <MCP_TOKEN>".
  - /scheda/...   la scheda chiede ogni ~2 s se ci sono comandi e rimanda le risposte.
                  Richiede l'intestazione "X-Token: <DEVICE_TOKEN>".

  I comandi sono le stesse righe JSON usate da Bluetooth, MQTT e HTTP locale.
*/

const ATTESA_RISPOSTA_MS = 12000;   // quanto Claude aspetta la scheda
const SCADENZA_COMANDO_MS = 20000;  // un comando non preso entro questo tempo scade

const TOOLS = [
  { name: "esp32_stato",
    description: "Legge lo stato della scheda ESP32-C3 di Luca: tempo di accensione, temperatura del chip, Wi-Fi (IP, segnale), LED e uscite accese con i secondi mancanti allo spegnimento automatico. Dice anche quando la scheda ha contattato il ponte l'ultima volta.",
    inputSchema: { type: "object", properties: {}, additionalProperties: false },
    annotations: { readOnlyHint: true } },
  { name: "esp32_led",
    description: "Accende (acceso=true) o spegne (acceso=false) il LED di bordo della scheda.",
    inputSchema: { type: "object", properties: { acceso: { type: "boolean" } }, required: ["acceso"], additionalProperties: false } },
  { name: "esp32_pin_scrivi",
    description: "Porta un'uscita digitale (GPIO 3, 5, 6, 7 o 10, logica 3,3 V) a 1 o a 0. Un'uscita a 1 torna a 0 da sola dopo durata_s secondi (1-300, default 10). Usala solo per ciò che l'utente ha chiesto esplicitamente.",
    inputSchema: { type: "object", properties: {
      pin: { type: "integer", enum: [3, 5, 6, 7, 10] },
      valore: { type: "integer", enum: [0, 1] },
      durata_s: { type: "integer", minimum: 1, maximum: 300 } },
      required: ["pin", "valore"], additionalProperties: false },
    annotations: { destructiveHint: true } },
  { name: "esp32_pin_leggi",
    description: "Legge il livello di un pin (GPIO 0, 1, 3, 5, 6, 7 o 10). Ingressi con pull-up: 1 = aperto, 0 = collegato a GND.",
    inputSchema: { type: "object", properties: { pin: { type: "integer", enum: [0, 1, 3, 5, 6, 7, 10] } },
      required: ["pin"], additionalProperties: false },
    annotations: { readOnlyHint: true } },
  { name: "esp32_tutto_spento",
    description: "Spegne subito il LED e tutte le uscite della scheda.",
    inputSchema: { type: "object", properties: {}, additionalProperties: false } },
  { name: "tv_accendi",
    description: "Accende la TV Samsung di Luca (UE40D5000) via HDMI-CEC.",
    inputSchema: { type: "object", properties: {}, additionalProperties: false } },
  { name: "tv_standby",
    description: "Mette in standby la TV Samsung di Luca via HDMI-CEC.",
    inputSchema: { type: "object", properties: {}, additionalProperties: false } },
  { name: "tv_stato",
    description: "Chiede alla TV Samsung, via HDMI-CEC, se è accesa o in standby.",
    inputSchema: { type: "object", properties: {}, additionalProperties: false },
    annotations: { readOnlyHint: true } },
  { name: "tv_ingresso",
    description: "Chiede alla TV Samsung di passare all'ingresso HDMI indicato (1-4). Su questo modello potrebbe non funzionare.",
    inputSchema: { type: "object", properties: { hdmi: { type: "integer", enum: [1, 2, 3, 4] } },
      required: ["hdmi"], additionalProperties: false } },
];

// La pagina https://luca-casarotto.github.io/ESP32/ può chiamare /mcp dal browser
const ORIGINI_CONSENTITE = ["https://luca-casarotto.github.io"];
function corsPer(request) {
  const o = request.headers.get("Origin");
  return ORIGINI_CONSENTITE.includes(o) ? {
    "Access-Control-Allow-Origin": o,
    "Access-Control-Allow-Methods": "POST, OPTIONS",
    "Access-Control-Allow-Headers": "Authorization, Content-Type, Mcp-Session-Id, Mcp-Protocol-Version",
    "Access-Control-Max-Age": "86400",
    "Vary": "Origin",
  } : {};
}

const json = (obj, status = 200, extra = {}) =>
  new Response(JSON.stringify(obj), { status, headers: { "Content-Type": "application/json", ...extra } });

// Confronto a tempo costante per i token
function tokenOk(dato, atteso) {
  if (!dato || !atteso) return false;
  const a = new TextEncoder().encode(dato), b = new TextEncoder().encode(atteso);
  if (a.length !== b.length) return false;
  let d = 0;
  for (let i = 0; i < a.length; i++) d |= a[i] ^ b[i];
  return d === 0;
}

const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

async function ultimoContatto(env) {
  const r = await env.DB.prepare("SELECT v FROM scheda WHERE k='visto'").first();
  return r ? r.v : null;
}

// Mette un comando in coda e aspetta la risposta della scheda
async function inviaAllaScheda(env, comando) {
  const ora = Date.now();
  await env.DB.prepare("DELETE FROM comandi WHERE creato < ?").bind(ora - 3600000).run();
  const ins = await env.DB.prepare("INSERT INTO comandi (riga, creato) VALUES (?, ?) RETURNING id")
    .bind(JSON.stringify(comando), ora).first();
  const id = ins.id;
  while (Date.now() - ora < ATTESA_RISPOSTA_MS) {
    await sleep(500);
    const r = await env.DB.prepare("SELECT stato, risposta FROM comandi WHERE id=?").bind(id).first();
    if (r && r.stato === "fatto") {
      try { return JSON.parse(r.risposta); } catch { return { ok: false, errore: "risposta non valida dalla scheda" }; }
    }
  }
  // Nessuna risposta: annulla il comando se non è ancora partito
  await env.DB.prepare("DELETE FROM comandi WHERE id=? AND stato='attesa'").bind(id).run();
  const visto = await ultimoContatto(env);
  const fa = visto ? Math.round((Date.now() - visto) / 1000) + " s fa" : "mai";
  return { ok: false, errore: `la scheda non ha risposto entro ${ATTESA_RISPOSTA_MS / 1000} s (ultimo contatto: ${fa}). È accesa e sulla Wi-Fi?` };
}

async function eseguiTool(env, name, args = {}) {
  switch (name) {
    case "esp32_stato": {
      const r = await inviaAllaScheda(env, { id: "cl", cmd: "stato" });
      const visto = await ultimoContatto(env);
      if (visto) r.ultimo_contatto_s = Math.round((Date.now() - visto) / 1000);
      return r;
    }
    case "esp32_led":
      return inviaAllaScheda(env, { id: "cl", cmd: "led", acceso: !!args.acceso });
    case "esp32_pin_scrivi": {
      const pin = Number(args.pin), valore = Number(args.valore);
      const durata_s = Math.max(1, Math.min(300, Number(args.durata_s ?? 10)));
      if (![3, 5, 6, 7, 10].includes(pin) || ![0, 1].includes(valore))
        return { ok: false, errore: "pin o valore non consentiti" };
      return inviaAllaScheda(env, { id: "cl", cmd: "pin_scrivi", pin, valore, durata_s });
    }
    case "esp32_pin_leggi": {
      const pin = Number(args.pin);
      if (![0, 1, 3, 5, 6, 7, 10].includes(pin)) return { ok: false, errore: "pin non consentito" };
      return inviaAllaScheda(env, { id: "cl", cmd: "pin_leggi", pin });
    }
    case "esp32_tutto_spento":
      return inviaAllaScheda(env, { id: "cl", cmd: "tutto_spento" });
    case "tv_accendi":
      return inviaAllaScheda(env, { id: "cl", cmd: "tv", azione: "accendi" });
    case "tv_standby":
      return inviaAllaScheda(env, { id: "cl", cmd: "tv", azione: "standby" });
    case "tv_stato":
      return inviaAllaScheda(env, { id: "cl", cmd: "tv", azione: "stato" });
    case "tv_ingresso": {
      const hdmi = Number(args.hdmi);
      if (![1, 2, 3, 4].includes(hdmi)) return { ok: false, errore: "hdmi deve essere 1, 2, 3 o 4" };
      return inviaAllaScheda(env, { id: "cl", cmd: "tv", azione: "ingresso", hdmi });
    }
    default:
      return null;
  }
}

// ---------- MCP (JSON-RPC 2.0 su Streamable HTTP, risposte JSON) ----------
async function gestisciRpc(env, msg) {
  const { id, method, params } = msg;
  const ok = (result) => ({ jsonrpc: "2.0", id, result });
  const err = (code, message) => ({ jsonrpc: "2.0", id, error: { code, message } });
  switch (method) {
    case "initialize":
      return ok({
        protocolVersion: params?.protocolVersion || "2025-06-18",
        capabilities: { tools: { listChanged: false } },
        serverInfo: { name: "esp32-ponte", version: "1.0.0" },
        instructions: "Strumenti per la scheda ESP32-C3 MEC_ESP32 di Luca. Esegui solo le azioni richieste; le uscite si spengono da sole dopo durata_s.",
      });
    case "ping":
      return ok({});
    case "tools/list":
      return ok({ tools: TOOLS });
    case "tools/call": {
      const out = await eseguiTool(env, params?.name, params?.arguments || {});
      if (out === null) return err(-32602, "strumento sconosciuto: " + params?.name);
      return ok({ content: [{ type: "text", text: JSON.stringify(out) }], isError: out.ok === false });
    }
    default:
      if (id === undefined) return null;          // notifiche: nessuna risposta
      return err(-32601, "metodo non supportato: " + method);
  }
}

async function gestisciMcp(request, env) {
  const h = corsPer(request);
  if (request.method === "OPTIONS") return new Response(null, { status: 204, headers: h });
  const auth = request.headers.get("Authorization") || "";
  if (!tokenOk(auth.replace(/^Bearer\s+/i, ""), env.MCP_TOKEN))
    return json({ error: "non autorizzato" }, 401, h);
  if (request.method === "GET") return new Response(null, { status: 405, headers: { Allow: "POST", ...h } });
  if (request.method === "DELETE") return new Response(null, { status: 204 });
  if (request.method !== "POST") return new Response(null, { status: 405 });

  let body;
  try { body = await request.json(); } catch { return json({ jsonrpc: "2.0", id: null, error: { code: -32700, message: "JSON non valido" } }, 400, h); }
  if (Array.isArray(body)) {
    const out = (await Promise.all(body.map((m) => gestisciRpc(env, m)))).filter(Boolean);
    return out.length ? json(out, 200, h) : new Response(null, { status: 202, headers: h });
  }
  const out = await gestisciRpc(env, body);
  return out ? json(out, 200, h) : new Response(null, { status: 202, headers: h });
}

// ---------- Endpoint per la scheda ----------
async function gestisciScheda(request, env, path) {
  if (!tokenOk(request.headers.get("X-Token"), env.DEVICE_TOKEN)) return json({ error: "non autorizzato" }, 401);
  const ora = Date.now();
  // "ultimo contatto": scritto al massimo ogni 30 s, per restare nei limiti gratuiti di D1
  const visto = await ultimoContatto(env);
  if (!visto || ora - visto > 30000)
    await env.DB.prepare("INSERT INTO scheda (k, v) VALUES ('visto', ?) ON CONFLICT(k) DO UPDATE SET v=excluded.v")
      .bind(ora).run();

  if (path === "/scheda/prossimo" && request.method === "GET") {
    const c = await env.DB.prepare(
      "UPDATE comandi SET stato='inviato' WHERE id = (SELECT id FROM comandi WHERE stato='attesa' AND creato > ? ORDER BY id LIMIT 1) RETURNING id, riga"
    ).bind(ora - SCADENZA_COMANDO_MS).first();
    if (!c) return new Response(null, { status: 204 });
    return json({ id: c.id, riga: c.riga });
  }
  if (path === "/scheda/risultato" && request.method === "POST") {
    const b = await request.json().catch(() => null);
    if (!b || typeof b.id !== "number" || typeof b.risposta !== "string") return json({ error: "dati non validi" }, 400);
    await env.DB.prepare("UPDATE comandi SET stato='fatto', risposta=? WHERE id=?").bind(b.risposta.slice(0, 4000), b.id).run();
    return json({ ok: true });
  }
  return json({ error: "non trovato" }, 404);
}

export default {
  async fetch(request, env) {
    const path = new URL(request.url).pathname.replace(/\/+$/, "") || "/";
    if (path === "/mcp") return gestisciMcp(request, env);
    if (path.startsWith("/scheda/")) return gestisciScheda(request, env, path);
    if (path === "/") return new Response("Ponte ESP32 attivo.\n", { headers: { "Content-Type": "text/plain; charset=utf-8" } });
    return new Response("Non trovato\n", { status: 404 });
  },
};
