#include "config.h"
#include <WiFi.h>
#include <WebServer.h>
#include <Update.h>
#include <Preferences.h>
#include <LittleFS.h>
#include <SD.h>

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
static bool upload_to_sd = false;

static bool valid_game_name(const String& n) {
    if (n.length() > 32 || !n.endsWith(".lua")) return false;
    for (char c : n)
        if (!isalnum(c) && c != '_' && c != '-' && c != '.') return false;
    return true;
}

static void list_storage_games(fs::FS& fs, const char* tag, String& html) {
    fs::File dir = fs.open("/games");
    if (!dir || !dir.isDirectory()) return;
    while (fs::File f = dir.openNextFile()) {
        if (!f.isDirectory()) {
            String name = f.name();
            name = name.substring(name.lastIndexOf('/') + 1);
            html += "<form method='POST' action='/delete' style='margin:6px 0'>[" + String(tag) + "] " + name +
                    " (" + String(f.size()) + " B) "
                    "<input type='hidden' name='target' value='" + String(tag) + "'>"
                    "<button name='f' value='" + name + "'>Delete</button></form>";
        }
        f.close();
    }
    dir.close();
}

static void send_games_page(const char* note) {
    bool sd_ready = sd_bus_begin();

    String html = "<!DOCTYPE html><html><head><meta name='viewport' content='width=device-width,initial-scale=1'>"
                  "<title>CYD Lua Games</title><style>"
                  "body{font-family:monospace;background:#000;color:#fff;padding:20px;max-width:480px;margin:auto}"
                  "select,input,button{font-family:monospace;background:#000;color:#fff;border:1px solid #fff;padding:6px;margin:4px 0}"
                  "button:hover{background:#fff;color:#000;cursor:pointer}"
                  "a{color:#fff}"
                  "</style></head><body>"
                  "<h2>LUA GAMES</h2><p>" + String(note) + "</p>"
                  "<p>Flash Free: " + String((LittleFS.totalBytes() - LittleFS.usedBytes()) / 1024) + " KB" +
                  (sd_ready ? " | SD Card: READY" : " | SD Card: NOT DETECTED") + "</p>"
                  "<form method='POST' action='/games?target=FLASH' enctype='multipart/form-data' "
                  "onsubmit=\"this.action='/games?target='+document.getElementById('tgt').value\">"
                  "<select id='tgt'>"
                  "<option value='FLASH'>Internal Flash</option>"
                  "<option value='SD'" + String(sd_ready ? "" : " disabled") + ">SD Card</option>"
                  "</select> "
                  "<input type='file' name='game' accept='.lua' required> "
                  "<button type='submit'>Upload</button></form><hr>";

    list_storage_games(LittleFS, "FLASH", html);
    if (sd_ready) {
        list_storage_games(SD, "SD", html);
    }
    sd_bus_end();

    html += "<hr><a href='/update'>&lt; Firmware OTA</a></body></html>";
    server.send(200, "text/html", html);
}

static void game_upload() {
    HTTPUpload& up = server.upload();
    if (up.status == UPLOAD_FILE_START) {
        upload_to_sd = (server.arg("target") == "SD");
        String fname = up.filename;
        fname = fname.substring(fname.lastIndexOf('/') + 1);
        fname = fname.substring(fname.lastIndexOf('\\') + 1);

        game_ok = valid_game_name(fname);
        game_path = "/games/" + fname;

        if (game_ok) {
            if (upload_to_sd) {
                if (sd_bus_begin()) {
                    if (!SD.exists("/games")) SD.mkdir("/games");
                    game_file = SD.open(game_path, FILE_WRITE);
                    game_ok = (bool)game_file;
                } else {
                    game_ok = false;
                }
            } else {
                game_file = LittleFS.open(game_path, "w");
                game_ok = (bool)game_file;
            }
        }
    } else if (up.status == UPLOAD_FILE_WRITE) {
        if (game_ok && game_file.write(up.buf, up.currentSize) != up.currentSize) {
            game_ok = false;
            game_file.close();
            if (upload_to_sd) SD.remove(game_path);
            else LittleFS.remove(game_path);
        }
    } else if (up.status == UPLOAD_FILE_END || up.status == UPLOAD_FILE_ABORTED) {
        if (game_file) {
            game_file.close();
            if (up.status == UPLOAD_FILE_ABORTED) {
                if (upload_to_sd) SD.remove(game_path);
                else LittleFS.remove(game_path);
            }
        }
        if (upload_to_sd) {
            sd_bus_end();
            upload_to_sd = false;
        }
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
        send_games_page(game_ok ? "Uploaded." : "Failed: invalid filename, SD missing, or storage full.");
        game_ok = false;
    }, game_upload);

    server.on("/delete", HTTP_POST, []() {
        String name = server.arg("f");
        bool from_sd = (server.arg("target") == "SD");
        if (valid_game_name(name)) {
            if (from_sd) {
                if (sd_bus_begin()) SD.remove("/games/" + name);
                sd_bus_end();
            } else {
                LittleFS.remove("/games/" + name);
            }
        }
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
