const express = require('express');
const http = require('http');
const socketIo = require('socket.io');
const path = require('path');
const axios = require('axios');
const fs = require('fs'); 

const app = express();
const server = http.createServer(app);
const io = socketIo(server);
const PORT = process.env.PORT || 3000;

// --- KONFIGURASI TELEGRAM ---
const TELE_TOKEN = '8258567781:AAEIY3nefHzgyjwxem87pDKEyvI_ShrFIE4'; 
const TELE_CHAT_ID = '1457168242';     

const OFFLINE_THRESHOLD = 180000; // 3 Menit
const CHECK_INTERVAL = 10000;     // Cek status tiap 10 detik

let galonStatus = {};

app.use(express.json());
app.use(express.static(path.join(__dirname, 'public')));

// --- 1. HELPER: LOAD REGISTRY (ONE DEVICE ONE KEY) ---
const loadRegistry = () => {
    try {
        if (fs.existsSync('./registry.json')) {
            const data = fs.readFileSync('./registry.json', 'utf8');
            return JSON.parse(data);
        }
        return {}; 
    } catch (err) {
        console.error("[ERROR] Gagal membaca registry.json:", err.message);
        return {};
    }
};

// --- 2. MIDDLEWARE: VALIDASI KEY TUNGGAL PER DEVICE ---
const validateUniqueKey = (req, res, next) => {
    const { device_id } = req.body;
    const clientKey = req.headers['x-api-key'];
    const registry = loadRegistry();

    // Validasi Sederhana: Cek apakah ID terdaftar dan apakah Key-nya cocok
    if (device_id && registry[device_id] && registry[device_id] === clientKey) {
        next();
    } else {
        console.warn(`\n[WARNING] Akses Ditolak! ID: ${device_id || 'NULL'} | Key Salah/Tidak Cocok`);
        res.status(401).json({ message: "Invalid API Key for this Device" });
    }
};

// --- 3. HELPER: KIRIM TELEGRAM (DIPANGGIL OTOMATIS OLEH SERVER) ---
const sendTelegramAlert = async (deviceId, espTime) => {
    const displayTime = espTime ? espTime : new Date().toLocaleString();
    const pesan = `⚠️ <b>LAPORAN GALON KOSONG</b>\n\n` +
                  `📍 Lokasi ID: <b>${deviceId}</b>\n` +
                  `⏰ Waktu: <i>${displayTime}</i>\n` +
                  `🔧 Status: <b>Segera Ganti!</b>`;
    try {
        await axios.post(`https://api.telegram.org/bot${TELE_TOKEN}/sendMessage`, {
            chat_id: TELE_CHAT_ID,
            text: pesan,
            parse_mode: 'HTML'
        });
        console.log(`[TELEGRAM] Alert sent for ${deviceId}`);
    } catch (error) {
        console.error(`[ERROR] Gagal kirim Telegram: ${error.message}`);
    }
};

// --- LOGIKA DETEKSI OFFLINE ---
setInterval(() => {
    let changed = false;
    const now = Date.now();
    for (const deviceId in galonStatus) {
        const lastSeen = new Date(galonStatus[deviceId].lastUpdateRaw).getTime();
        if (now - lastSeen > OFFLINE_THRESHOLD) {
            if (galonStatus[deviceId].connection !== "OFFLINE") {
                galonStatus[deviceId].connection = "OFFLINE";
                changed = true;
                console.log(`\n[ALERT] ${deviceId} TERPUTUS (OFFLINE)`);
            }
        }
    }
    if (changed) io.emit('galon_update', galonStatus);
}, CHECK_INTERVAL);

// --- HELPER UPDATE DATA ---
const updateDeviceData = (deviceId, status, ip, eventType, espTime = null) => {
    console.log(`\n[${eventType}] ID: ${deviceId} | Status: ${status}`);
    const finalTime = espTime ? espTime : new Date().toLocaleString();

    galonStatus[deviceId] = {
        status: status,
        connection: "ONLINE",
        ip: ip,
        lastUpdate: finalTime,
        lastUpdateRaw: new Date()
    };
    io.emit('galon_update', galonStatus);
};

// --- ROUTES API ---

// 1. Galon Kosong (Sekarang otomatis trigger Telegram)
app.post('/api/galon/kosong', validateUniqueKey, (req, res) => {
    const { device_id, ip, esp_time } = req.body;
    updateDeviceData(device_id, "EMPTY", ip, "GALON-KOSONG", esp_time);
    
    // SERVER-SIDE PUSH: Kirim Telegram tanpa nunggu request dari ESP
    sendTelegramAlert(device_id, esp_time);
    
    res.status(200).json({ status: "OK", message: "Status updated & Telegram alert triggered" });
});

// 2. Galon Terisi / Diganti
app.post('/api/galon/ganti', validateUniqueKey, (req, res) => {
    const { device_id, ip, esp_time } = req.body;
    updateDeviceData(device_id, "FILLED", ip, "GALON-DIPERBARUI", esp_time);
    res.status(200).json({ status: "OK" });
});

// 3. Heartbeat / Breathing
app.post('/api/breathing', validateUniqueKey, (req, res) => {
    const { device_id, ip, esp_time } = req.body;
    if (!galonStatus[device_id] || galonStatus[device_id].connection === "OFFLINE") {
        updateDeviceData(device_id, (galonStatus[device_id] ? galonStatus[device_id].status : "UNKNOWN"), ip, "DEVICE-CONNECTED", esp_time);
    } else {
        process.stdout.write("."); 
        galonStatus[device_id].lastUpdate = esp_time ? esp_time : new Date().toLocaleString();
        galonStatus[device_id].lastUpdateRaw = new Date();
        galonStatus[device_id].ip = ip;
        galonStatus[device_id].connection = "ONLINE";
        io.emit('galon_update', galonStatus);
    }
    res.status(200).json({ status: "ALIVE" });
});

io.on('connection', (socket) => {
    socket.emit('galon_update', galonStatus);
});

server.listen(PORT, '0.0.0.0', () => {
    console.log(`\n=========================================`);
    console.log(` SERVER MONITORING - SMART DISPENSER`);
    console.log(` STATUS    : One Device One Key Active`);
    console.log(` DASHBOARD : http://localhost:${PORT}`);
    console.log(`=========================================\n`);
});