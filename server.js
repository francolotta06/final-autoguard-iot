const express = require('express');
const cors = require('cors');
const path = require('path');
const { SerialPort } = require('serialport');
const { ReadlineParser } = require('@serialport/parser-readline');

const app = express();
const PORT = process.env.PORT || 3000;
const IS_VERCEL = Boolean(process.env.VERCEL);

// ⚠️ CAMBIÁ ESTO POR TU PUERTO COM DE ARDUINO (ej: 'COM3', 'COM4' en Windows o '/dev/ttyUSB0' en Linux)
const ARDUINO_PORT = process.env.COM_PORT || 'COM3';
const BAUD_RATE = 9600;

app.use(cors());
app.use(express.json());
app.use(express.static(path.join(__dirname, 'public')));

// ==========================================================
// 1. BASE DE DATOS SQLITE (solo fuera de Vercel)
// ==========================================================
let db = null;

if (!IS_VERCEL) {
  const sqlite3 = require('sqlite3').verbose();
  db = new sqlite3.Database('./autoguard.db', (err) => {
    if (err) console.error('Error abriendo SQLite:', err.message);
    else console.log('✅ Base de datos SQLite conectada (autoguard.db)');
  });

  db.serialize(() => {
    db.run(`
      CREATE TABLE IF NOT EXISTS lecturas (
        id INTEGER PRIMARY KEY AUTOINCREMENT,
        timestamp DATETIME DEFAULT (datetime('now', 'localtime')),
        modo TEXT NOT NULL,
        distancia INTEGER NOT NULL,
        estado TEXT NOT NULL,
        alarma INTEGER NOT NULL,
        distancia_base INTEGER NOT NULL
      )
    `);
  });
}

// ==========================================================
// 2. ESTADO EN MEMORIA Y PUENTE SERIAL UART
// ==========================================================
let ultimoEstado = {
  conectado: false,
  modo: 'ACTIVO',
  distancia: -1,
  estado: IS_VERCEL ? 'DEMO_WEB' : 'DESCONECTADO',
  alarma: false,
  silencio: false,
  base: 40,
  timestamp: new Date().toLocaleTimeString()
};

let ultimoGuardadoDB = 0;
let estadoAnteriorDB = '';
let serialPort = null;

function iniciarSerial() {
  if (IS_VERCEL) {
    console.log('🌐 Ejecutando en Vercel: puerto serie deshabilitado.');
    return;
  }

  serialPort = new SerialPort({
    path: ARDUINO_PORT,
    baudRate: BAUD_RATE,
    autoOpen: false
  });

  const parser = serialPort.pipe(new ReadlineParser({ delimiter: '\r\n' }));

  serialPort.open((err) => {
    if (err) {
      console.warn(`⚠️ No se pudo abrir ${ARDUINO_PORT}: ${err.message}`);
      console.warn('   Verificá el puerto COM en el Administrador de Dispositivos o cerrá el Monitor Serie de Arduino IDE.');
      return;
    }
    console.log(`🔌 Conectado a Arduino en ${ARDUINO_PORT} (${BAUD_RATE} baudios)`);
    ultimoEstado.conectado = true;
  });

  parser.on('data', (linea) => {
    try {
      const data = JSON.parse(linea.trim());
      ultimoEstado = {
        conectado: true,
        ...data,
        timestamp: new Date().toLocaleTimeString()
      };

      const ahora = Date.now();
      const cambioCritico = data.estado !== estadoAnteriorDB;

      if (db && (ahora - ultimoGuardadoDB >= 2000 || cambioCritico)) {
        ultimoGuardadoDB = ahora;
        estadoAnteriorDB = data.estado;

        db.run(
          `INSERT INTO lecturas (modo, distancia, estado, alarma, distancia_base) VALUES (?, ?, ?, ?, ?)`,
          [data.modo, data.distancia, data.estado, data.alarma ? 1 : 0, data.base]
        );
      }
    } catch (e) {
      // Ignora líneas parciales al abrir el puerto
    }
  });

  serialPort.on('close', () => {
    console.warn('🔌 Puerto serie desconectado.');
    ultimoEstado.conectado = false;
  });
}

iniciarSerial();

// ==========================================================
// 3. ENDPOINTS REST PARA EL DASHBOARD
// ==========================================================

app.get('/api/estado', (req, res) => {
  res.json(ultimoEstado);
});

app.get('/api/historial', (req, res) => {
  if (!db) {
    return res.json([]);
  }

  db.all(
    `SELECT id, timestamp, modo, distancia, estado, alarma, distancia_base 
     FROM lecturas 
     ORDER BY id DESC 
     LIMIT 40`,
    [],
    (err, rows) => {
      if (err) return res.status(500).json({ error: err.message });
      res.json(rows.reverse());
    }
  );
});

app.post('/api/comando', (req, res) => {
  const { cmd } = req.body;
  if (!cmd || !['M', 'S', 'T'].includes(cmd.toUpperCase())) {
    return res.status(400).json({ error: 'Comando inválido. Use M, S o T.' });
  }

  if (!serialPort || !serialPort.isOpen) {
    return res.status(503).json({ error: 'Arduino no conectado en puerto serie.' });
  }

  serialPort.write(cmd.toUpperCase(), (err) => {
    if (err) return res.status(500).json({ error: err.message });
    res.json({ ok: true, comandoEnviado: cmd.toUpperCase() });
  });
});

app.delete('/api/historial', (req, res) => {
  if (!db) {
    return res.json({ ok: true });
  }

  db.run(`DELETE FROM lecturas`, [], (err) => {
    if (err) return res.status(500).json({ error: err.message });
    res.json({ ok: true });
  });
});

app.listen(PORT, () => {
  console.log(`🚀 Dashboard AutoGuard corriendo en http://localhost:${PORT}`);
});