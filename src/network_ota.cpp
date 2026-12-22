#include "config.h"
#include <WiFi.h>
#include <WebServer.h>
#include <Update.h>
#include <Preferences.h>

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
    "<p id='st'></p></div></body></html>";

static void start_ota_server() {
    if (server_started) return;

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
