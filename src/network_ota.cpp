#include "config.h"
#include <WiFi.h>
#include <WebServer.h>
#include <Update.h>
#include <Preferences.h>
#include <LittleFS.h>
using fs::File;

static WebServer server(80);
static bool server_started = false;
static bool wifi_configured = false;
static uint32_t last_reconnect_ms = 0;

static const char* OTA_HTML =
    "<!DOCTYPE html><html><head><meta name='viewport' content='width=device-width,initial-scale=1'>"
    "<title>CYD Arcade OTA</title><style>"
    "body{font-family:monospace;background:#000;color:#fff;text-align:center;padding:30px}"
    ".box{border:2px solid #fff;padding:20px;max-width:360px;margin:auto}"
    "input,button{font-family:monospace;background:#000;color:#fff;border:2px solid #fff;padding:10px;margin:10px 0;width:90%}"
    "button:hover{background:#fff;color:#000;cursor:pointer}"
    "</style></head><body><div class='box'><h2>CYD ARCADE OTA</h2>"
    "<p>Select compiled <b>firmware.bin</b></p>"
    "<form method='POST' action='/update' enctype='multipart/form-data' onsubmit=\"document.getElementById('st').innerText='FLASHING... DO NOT UNPLUG';\">"
    "<input type='file' name='update' accept='.bin' required><br>"
    "<button type='submit'>FLASH FIRMWARE.BIN</button></form>"
    "<p id='st'></p><a style='color:#fff' href='/games'>LUA GAMES</a></div></body></html>";

static fs::File game_file;
static String game_path;
static bool game_ok = false;

static bool valid_game_name(const String& n) {
    if (n.length() > 32 || !n.endsWith(".lua")) return false;
    for (char c : n)
        if (!isalnum(c) && c != '_' && c != '-' && c != '.') return false;
    return true;
}

static void send_games_page(const char* note) {
    String html = "<meta name='viewport' content='width=device-width'><body style='font-family:monospace'>"
                  "<h2>LUA GAMES</h2><p>" + String(note) + "</p>"
                  "<p>Free: " + String((LittleFS.totalBytes() - LittleFS.usedBytes()) / 1024) + " KB</p>"
                  "<form method='POST' action='/games' enctype='multipart/form-data'>"
                  "<input type='file' name='game' accept='.lua' required> <button>Upload</button></form>";
    fs::File dir = LittleFS.open("/games");
    while (fs::File f = dir.openNextFile()) {
        String name = f.name();
        html += "<form method='POST' action='/delete'>" + name + " (" + String(f.size()) + " B) "
                "<button name='f' value='" + name + "'>Delete</button></form>";
    }
    server.send(200, "text/html", html);
}

static void game_upload() {
    HTTPUpload& up = server.upload();
    if (up.status == UPLOAD_FILE_START) {
        game_ok = valid_game_name(up.filename);
        game_path = "/games/" + up.filename;
        if (game_ok) {
            game_file = LittleFS.open(game_path, "w");
            game_ok = game_file;
        }
    } else if (up.status == UPLOAD_FILE_WRITE) {
        if (game_ok && game_file.write(up.buf, up.currentSize) != up.currentSize) {
            game_ok = false;   // flash is full
            game_file.close();
            LittleFS.remove(game_path);
        }
    } else if (game_file) {
        game_file.close();
        if (up.status == UPLOAD_FILE_ABORTED) LittleFS.remove(game_path);
    }
}

static void start_ota_server() {
    if (server_started) return;
    static bool routes_added = false;
    if (routes_added) {
        server.begin();
        server_started = true;
        return;
    }
    routes_added = true;

    server.on("/", HTTP_GET, []() {
        server.sendHeader("Location", "/update");
        server.send(302, "text/plain", "");
    });

    server.on("/update", HTTP_GET, []() {
        server.send(200, "text/html", OTA_HTML);
    });

    server.on("/update", HTTP_POST, []() {
        bool ok = !Update.hasError();
        server.sendHeader("Connection", "close");
        server.send(200, "text/plain", ok ? "OTA SUCCESS! REBOOTING..." : ("OTA FAILED: " + String(Update.errorString())));
        delay(800);
        if (ok) ESP.restart();
    }, []() {
        HTTPUpload& upload = server.upload();
        if (upload.status == UPLOAD_FILE_START) {
            hw_stop_game_timer();
            if (!Update.begin(UPDATE_SIZE_UNKNOWN, U_FLASH)) {
                Update.printError(Serial);
            }
        } else if (upload.status == UPLOAD_FILE_WRITE) {
            if (Update.write(upload.buf, upload.currentSize) != upload.currentSize) {
                Update.printError(Serial);
            }
        } else if (upload.status == UPLOAD_FILE_END) {
            if (!Update.end(true)) {
                Update.printError(Serial);
            }
        } else if (upload.status == UPLOAD_FILE_ABORTED) {
            Update.abort();
        }
    });

    server.on("/games", HTTP_GET, []() { send_games_page(""); });
    server.on("/games", HTTP_POST, []() {
        send_games_page(game_ok ? "Uploaded." : "Failed: bad name or not enough space.");
        game_ok = false;
    }, game_upload);
    server.on("/delete", HTTP_POST, []() {
        String name = server.arg("f");
        if (valid_game_name(name)) LittleFS.remove("/games/" + name);
        send_games_page("Deleted.");
    });

    server.begin();
    server_started = true;
}

void net_init() {
    Preferences net_prefs;
    net_prefs.begin("cyd_net", true);
    String ssid = net_prefs.getString("ssid", "");
    String pass = net_prefs.getString("pass", "");
    net_prefs.end();

    if (!sys_state.wifi_enabled || ssid.length() == 0) {
        wifi_configured = false;
        if (server_started) {
            server.stop();
            server_started = false;
        }
        WiFi.disconnect(true);
        WiFi.mode(WIFI_OFF);
        return;
    }

    wifi_configured = true;
    WiFi.mode(WIFI_STA);
    WiFi.setSleep(false);
    WiFi.setAutoReconnect(true);
    WiFi.begin(ssid.c_str(), pass.c_str());
    last_reconnect_ms = millis();
}

void net_loop() {
    if (!sys_state.wifi_enabled || !wifi_configured) return;

    if (WiFi.status() == WL_CONNECTED) {
        if (!server_started) start_ota_server();
        server.handleClient();
    } else if (millis() - last_reconnect_ms > 10000) {
        last_reconnect_ms = millis();
        WiFi.reconnect();
    }
}

String net_get_status() {
    if (!sys_state.wifi_enabled) return "WIFI: OFF";
    if (!wifi_configured) return "WIFI: NO SSID SET";
    if (WiFi.status() == WL_CONNECTED) {
        return "OTA: http://" + WiFi.localIP().toString() + "/update";
    }
    return "WIFI: CONNECTING...";
}
