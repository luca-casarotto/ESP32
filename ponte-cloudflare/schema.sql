CREATE TABLE IF NOT EXISTS comandi (
  id INTEGER PRIMARY KEY AUTOINCREMENT,
  riga TEXT NOT NULL,          -- JSON del comando per la scheda
  stato TEXT NOT NULL DEFAULT 'attesa',   -- attesa | inviato | fatto
  risposta TEXT,
  creato INTEGER NOT NULL      -- millisecondi
);
CREATE TABLE IF NOT EXISTS scheda (
  k TEXT PRIMARY KEY,
  v INTEGER
);
