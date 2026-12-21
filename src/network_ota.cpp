#include "config.h"
#include <WiFi.h>
#include <WebServer.h>
#include <Update.h>
#include <Preferences.h>

static WebServer server(80);
static bool server_started = false;
static Preferences net_prefs;

static const char* OTA_HTML =
    "<!DOCTYPE html><html><head><meta name='viewport' content='width=device-width,initial-scale=1'>"
    "<title>CYD Arcade OTA</title><style>"
    "body{font-family:monospace;background:#000;color:#fff;text-align:center;padding:30px}"
    ".box{border:2px solid #fff;padding:20px;max-width:360px;margin:auto}"
    "input,button{font-family:monospace;background:#000;color:#fff;border:2px solid #fff;padding:10px;margin:10px 0;width:90%}"
    "button:hover{background:#fff;color:#000;cursor:pointer}"
    "</style></head><body><div class='box'><h2>CYD ARCADE OTA</h2>"
    "<form method='POST' action='/update' enctype='multipart/form-data'>"
    "<input type='file' name='update' accept='.bin' required><br>"
    "<button type='submit'>FLASH FIRMWARE.BIN</button></form></div></body></html>";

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
        server.send(200, "text/plain", Update.hasError() ? "OTA FAILED!" : "OTA SUCCESS! REBOOTING...");
        delay(500);
        ESP.restart();
    }, []() {
        HTTPUpload& upload = server.upload();
        if (upload.status == UPLOAD_FILE_START) {
            Update.begin(UPDATE_SIZE_UNKNOWN);
        } else if (upload.status == UPLOAD_FILE_WRITE) {
            Update.write(upload.buf, upload.currentSize);
        } else if (upload.status == UPLOAD_FILE_END) {
            Update.end(true);
        }
    });

    server.begin();
    server_started = true;
}

void net_init() {
    net_prefs.begin("cyd_net", true);
    String ssid = net_prefs.getString("ssid", "");
    String pass = net_prefs.getString("pass", "");
    net_prefs.end();

    if (!sys_state.wifi_enabled || ssid.length() == 0) {
        WiFi.disconnect(true);
        WiFi.mode(WIFI_OFF);
        return;
    }

    WiFi.mode(WIFI_STA);
    WiFi.begin(ssid.c_str(), pass.c_str());
}

void net_loop() {
    if (sys_state.wifi_enabled && WiFi.status() == WL_CONNECTED) {
        if (!server_started) start_ota_server();
        server.handleClient();
    }
}

String net_get_status() {
    if (!sys_state.wifi_enabled) return "WIFI: OFF";
    if (WiFi.status() == WL_CONNECTED) {
        return "IP: " + WiFi.localIP().toString() + " (/update)";
    }
    return "WIFI: CONNECTING...";
}
