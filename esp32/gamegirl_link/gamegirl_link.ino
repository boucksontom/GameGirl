// Compagnon ESP32 de la GameGirl : pont USB, Wi-Fi de mise à jour et cartes NFC.
// Protocole avec la console : firmware/Game/menu/remote.h.
//
// Arduino : carte « ESP32C3 Dev Module » (console v1) ou « ESP32S3 Dev Module »
// (carte v2), USB CDC On Boot = Enabled, partition « No OTA (2MB APP/2MB
// SPIFFS) », bibliothèque « Adafruit PN532 ».

#include <Adafruit_PN532.h>
#include <LittleFS.h>
#include <Preferences.h>
#include <WebServer.h>
#include <WiFi.h>
#include <Wire.h>
#include "page.h"
#include "stm32_flash.h"

#if CONFIG_IDF_TARGET_ESP32S3
// Carte v2 (PCB-v2/radio.kicad_sch)
const int PIN_TX = 17;
const int PIN_RX = 18;
const int PIN_BOOT0 = 4;
const int PIN_NRST = 5;
const int PIN_SDA = 8;
const int PIN_SCL = 9;
const int PIN_CC1 = 1;
const int PIN_CC2 = 2;
const int PIN_ILIM_HI = 7;      // haut = 1,3 A sur l'USB au lieu de 0,5 A
const int CC_1A5_MV = 700;      // au-delà, le chargeur USB-C annonce au moins 1,5 A
#else
// Module ESP32-C3 câblé sur une console v1. Le secours par BOOT0 exige aussi PB2
// (BOOT1, broche 48 du STM32) à GND : elle est en l'air sur la v1.
const int PIN_TX = 4;      // -> J4.2 (UART_RX, PA10)
const int PIN_RX = 5;      // <- J4.1 (UART_TX, PA9)
const int PIN_BOOT0 = 3;   // -> R9, côté BOOT0
const int PIN_NRST = 10;   // -> J3.5, drain ouvert
const int PIN_SDA = 6;     // PN532
const int PIN_SCL = 7;
#endif

const uint32_t BAUD = 115200;
const uint32_t WIFI_IDLE_MS = 10 * 60 * 1000;   // Wi-Fi coupé sans visiteur
const uint32_t BRIDGE_IDLE_MS = 15 * 1000;      // fin du pont USB, ordinateur débranché
const uint32_t ERASE_MAX_MS = 70 * 1000;        // fin du pont USB, ordinateur présent
const char IMAGE[] = "/firmware.bin";

HardwareSerial &console = Serial1;
Adafruit_PN532 nfc(-1, -1, &Wire);   // sans IRQ ni RESET
WebServer server(80);
String ssid, password;
bool nfc_ready = false, wifi_on = false;

// Pont USB en 8E1 pendant qu'un ordinateur parle au bootloader
bool bridging = false;
uint32_t bridge_activity = 0;

String console_line, usb_line, scores_html;
bool scores_done = false;
volatile bool update_ok = false;
uint32_t wifi_activity = 0;

String update_status = "";
bool update_pending = false;
File upload;

// ---- Console ----------------------------------------------------------------

void console_mode(uint32_t config) {
  console.flush();
  console.end();
  console.setRxBufferSize(2048);
  console.begin(BAUD, config, PIN_RX, PIN_TX);
}

void start_bridge() {
  console_mode(SERIAL_8E1);
  bridging = true;
  bridge_activity = millis();
}

// Force le bootloader par les broches, même si le programme est effacé
void hardware_bootloader() {
  digitalWrite(PIN_BOOT0, HIGH);
  digitalWrite(PIN_NRST, LOW);
  delay(20);
  digitalWrite(PIN_NRST, HIGH);
  delay(100);
  digitalWrite(PIN_BOOT0, LOW);
}

void handle_console_line(const String &line) {
  if (line == "@OK UPDATE") update_ok = true;
  else if (line == "@WIFI ON") wifi_start();
  else if (line == "@WIFI OFF") wifi_stop();
  else if (line == "@OK SCORES") scores_done = true;
  else if (line.startsWith("@SCORE ")) {
    int space = line.indexOf(' ', 7);
    if (space > 0)
      scores_html += "<tr><th scope=\"row\">" + line.substring(7, space) + "</th><td>" +
                     String(line.substring(space + 1).toInt()) + "</td></tr>";
  }
}

// Lit la console ligne par ligne ; copie tout vers l'USB pour voir les printf
void poll_console() {
  while (console.available()) {
    char c = console.read();
    if (Serial) Serial.write(c);
    if (c == '\n' || c == '\r') {
      if (console_line.length()) handle_console_line(console_line);
      console_line = "";
    } else if (console_line.length() < 100) {
      console_line += c;
    }
  }
}

void bridge() {
  uint8_t buffer[256];
  size_t length = min((size_t)Serial.available(), sizeof buffer);
  if (length) {
    length = Serial.read(buffer, length);
    console.write(buffer, length);
    bridge_activity = millis();
  }
  length = min((size_t)console.available(), sizeof buffer);
  if (length) {
    length = console.read(buffer, length);
    Serial.write(buffer, length);
    bridge_activity = millis();
  }
  // Un effacement peut rester silencieux une minute : on ne coupe avant que si
  // l'ordinateur est parti
  if (millis() - bridge_activity > (Serial ? ERASE_MAX_MS : BRIDGE_IDLE_MS)) {
    bridging = false;
    console_mode(SERIAL_8N1);
  }
}

// Commandes tapées ou envoyées par l'ordinateur
void poll_usb() {
  while (Serial.available()) {
    char c = Serial.read();
    if (c != '\n' && c != '\r') {
      if (usb_line.length() < 100) usb_line += c;
      continue;
    }
    if (usb_line == "@BOOT") {
      hardware_bootloader();
      Serial.print("\n@OK UPDATE\n");
      start_bridge();
    } else if (usb_line.length()) {
      update_ok = false;
      console.print("\n" + usb_line + "\n");
      if (usb_line == "@UPDATE") {
        for (uint32_t start = millis(); !update_ok && millis() - start < 1200; delay(5)) poll_console();
        if (update_ok) start_bridge();
      }
    }
    usb_line = "";
    if (bridging) return;
  }
}

// ---- NFC --------------------------------------------------------------------

// Texte d'une carte NTAG21x : premier enregistrement NDEF de type « T »
String read_card() {
  uint8_t uid[7], uid_length, data[48];
  if (!nfc.readPassiveTargetID(PN532_MIFARE_ISO14443A, uid, &uid_length, 50) || uid_length != 7) return "";
  for (int page = 0; page < 12; page++)
    if (!nfc.ntag2xx_ReadPage(4 + page, data + 4 * page)) return "";

  // 03 longueur | D1 01 longueur 54 | taille de la langue, langue, texte
  int at = data[0] == 0x01 ? 5 : 0;   // bloc de contrôle présent sur certaines cartes
  if (data[at] != 0x03 || data[at + 2] != 0xD1 || data[at + 3] != 0x01 || data[at + 5] != 'T') return "";
  int language = data[at + 6] & 0x3F;
  int length = data[at + 4] - 1 - language;
  int start = at + 7 + language;
  if (length <= 0 || length > 20 || start + length > (int)sizeof data) return "";

  String text;
  for (int i = 0; i < length; i++) {
    char c = toupper(data[start + i]);
    if (!isalnum(c)) return "";   // jamais de saut de ligne ni de '@' vers la console
    text += c;
  }
  return text;
}

// Une carte n'est envoyée qu'une fois, jusqu'à ce qu'on la retire
void poll_nfc() {
  static uint32_t last_poll = 0, last_seen = 0;
  static String current;
  if (!nfc_ready || millis() - last_poll < 300) return;
  last_poll = millis();

  String card = read_card();
  if (card.length()) {
    last_seen = millis();
    if (card != current) console.print("\n@NFC " + card + "\n");
    current = card;
  } else if (millis() - last_seen > 1500) {
    current = "";
  }
}

// ---- Wi-Fi ------------------------------------------------------------------

void wifi_start() {
  if (!wifi_on) {
    WiFi.mode(WIFI_AP);
    WiFi.softAP(ssid.c_str(), password.c_str());
    server.begin();
    wifi_on = true;
  }
  wifi_activity = millis();
  console.print("\n@WIFI " + ssid + " " + password + "\n");
}

void wifi_stop() {
  if (!wifi_on || update_pending) return;
  server.stop();
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_OFF);
  wifi_on = false;
}

void send_page() {
  if (update_pending) {   // la liaison est occupée par l'écriture
    server.send(503, "text/plain; charset=utf-8", update_status);
    return;
  }
  scores_html = "";
  scores_done = false;
  console.print("\n@SCORES\n");
  for (uint32_t start = millis(); !scores_done && millis() - start < 1000; delay(5)) poll_console();

  String page = PAGE;
  page.replace("%SCORES%", scores_html.length() ? scores_html : "<tr><td>Console occupée</td></tr>");
  server.send(200, "text/html; charset=utf-8", page);
}

void receive_upload() {
  HTTPUpload &part = server.upload();
  if (update_pending) return;
  if (part.status == UPLOAD_FILE_START) {
    upload = LittleFS.open(IMAGE, "w");
  } else if (part.status == UPLOAD_FILE_WRITE && upload) {
    if (upload.write(part.buf, part.currentSize) != part.currentSize) upload.close();
  } else if (part.status == UPLOAD_FILE_END || part.status == UPLOAD_FILE_ABORTED) {
    if (upload) upload.close();
  }
}

void finish_upload() {
  if (update_pending) {
    server.send(409, "text/plain; charset=utf-8", "Erreur : mise à jour déjà en cours.");
    return;
  }
  File image = LittleFS.open(IMAGE, "r");
  const char *problem = image ? stm32_check_image(image) : "Envoi incomplet.";
  // Contre un envoi coupé par manque de place : la taille reçue doit être celle écrite
  if (!problem && image.size() != server.upload().totalSize) problem = "Envoi incomplet.";
  if (image) image.close();
  if (problem) {
    server.send(400, "text/plain; charset=utf-8", String("Erreur : ") + problem);
    return;
  }
  update_status = "Préparation…";
  update_pending = true;
  server.send(202, "text/plain; charset=utf-8", update_status);
}

void flash_progress(const char *step, int percent) {
  update_status = String(step) + "… " + percent + " %";
  server.handleClient();   // la page continue de suivre l'avancement
}

void run_update() {
  update_ok = false;
  console.print("\n@UPDATE\n");
  for (uint32_t start = millis(); !update_ok && millis() - start < 1500; delay(5)) poll_console();
  if (update_ok) {
    for (uint32_t start = millis(); millis() - start < 4000; delay(5)) server.handleClient();
  } else {
    hardware_bootloader();
  }

  console_mode(SERIAL_8E1);
  File image = LittleFS.open(IMAGE, "r");
  const char *problem = stm32_flash(console, image, flash_progress);
  image.close();
  console_mode(SERIAL_8N1);
  update_status = problem ? String("Erreur : ") + problem : String("Terminé : la console redémarre.");
  update_pending = false;
  wifi_activity = millis();
}

// ---- Démarrage ----------------------------------------------------------------

// Nom et mot de passe propres à chaque console, tirés une seule fois
void load_identity() {
  Preferences prefs;
  prefs.begin("gamegirl", false);
  password = prefs.getString("password", "");
  if (password.length() != 8) {
    const char digits[] = "23456789";   // sans 0 ni 1, qui se lisent mal
    password = "";
    for (int i = 0; i < 8; i++) password += digits[esp_random() % 8];
    prefs.putString("password", password);
  }
  prefs.end();
  char name[16];
  snprintf(name, sizeof name, "GameGirl-%04X", (unsigned)(ESP.getEfuseMac() >> 32) & 0xFFFF);
  ssid = name;
}

#if CONFIG_IDF_TARGET_ESP32S3
// Deux lectures d'accord avant de monter, une seule pour redescendre
void update_usb_limit() {
  static uint32_t last = 0;
  static bool strong_before = false;
  if (millis() - last < 200) return;
  last = millis();
  bool strong = max(analogReadMilliVolts(PIN_CC1), analogReadMilliVolts(PIN_CC2)) > CC_1A5_MV;
  digitalWrite(PIN_ILIM_HI, strong && strong_before);
  strong_before = strong;
}
#endif

void setup() {
#if CONFIG_IDF_TARGET_ESP32S3
  digitalWrite(PIN_ILIM_HI, LOW);
  pinMode(PIN_ILIM_HI, OUTPUT);
#endif
  pinMode(PIN_BOOT0, OUTPUT);
  digitalWrite(PIN_BOOT0, LOW);
  digitalWrite(PIN_NRST, HIGH);
  pinMode(PIN_NRST, OUTPUT_OPEN_DRAIN);

  Serial.begin(BAUD);
  Serial.setTxTimeoutMs(0);   // ne pas bloquer si aucun ordinateur n'écoute
  console_mode(SERIAL_8N1);
  LittleFS.begin(true);
  WiFi.mode(WIFI_STA);        // la radio donne son aléa à esp_random()
  load_identity();
  WiFi.mode(WIFI_OFF);

  Wire.begin(PIN_SDA, PIN_SCL);
  nfc.begin();
  nfc_ready = nfc.getFirmwareVersion() != 0;
  if (nfc_ready) {
    nfc.setPassiveActivationRetries(1);
    nfc.SAMConfig();
  }

  server.on("/", HTTP_GET, send_page);
  server.on("/status", HTTP_GET, [] { server.send(200, "text/plain; charset=utf-8", update_status); });
  server.on("/update", HTTP_POST, finish_upload, receive_upload);
}

void loop() {
#if CONFIG_IDF_TARGET_ESP32S3
  update_usb_limit();
#endif
  if (bridging) {
    bridge();
    return;
  }
  poll_console();
  poll_usb();
  if (update_pending) {
    run_update();
    return;
  }
  poll_nfc();
  if (wifi_on) {
    server.handleClient();
    if (WiFi.softAPgetStationNum() > 0) wifi_activity = millis();
    if (millis() - wifi_activity > WIFI_IDLE_MS) wifi_stop();
  }
  delay(2);
}
