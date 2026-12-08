#include "web.h"

#include <Arduino.h>
#include <ESPmDNS.h>
#include <LittleFS.h>
#include <WebServer.h>

#include "config.h"
#include "net.h"
#include "storage.h"

static WebServer server(WEB_PORT);
static App *gApp = nullptr;
static Platform *gPlatform = nullptr;
static bool running = false;
static uint32_t mdnsForConnect = 0;   // netConnectCount() mDNS was last started for

static const char FALLBACK_PAGE[] =
    "<!doctype html><html><head><meta name=viewport content='width=device-width'><title>W2MXL Shack Board</title>"
    "</head><body style='font-family:sans-serif;max-width:32em;margin:2em auto'><h1>W2MXL Shack Board</h1>"
    "<p>The board is running, but the setup page files are missing from its storage.</p>"
    "<p>Upload them over USB with <code>pio run -e dev -t uploadfs</code> (see firmware/README.md).</p>"
    "<p>Status: <a href='/api/status'>/api/status</a></p></body></html>";

static const char *contentTypeFor(const String &path) {
  struct Ext {
    const char *ext, *type;
  };
  static const Ext types[] = {{".html", "text/html; charset=utf-8"},
                              {".css", "text/css"},
                              {".js", "application/javascript"},
                              {".json", "application/json"},
                              {".png", "image/png"},
                              {".gif", "image/gif"},
                              {".svg", "image/svg+xml"},
                              {".ico", "image/x-icon"},
                              {".txt", "text/plain"},
                              {".woff2", "font/woff2"}};
  for (const Ext &e : types)
    if (path.endsWith(e.ext)) return e.type;
  return "application/octet-stream";
}

static const char *methodName(HTTPMethod m) {
  switch (m) {
    case HTTP_GET: return "GET";
    case HTTP_POST: return "POST";
    case HTTP_PUT: return "PUT";
    case HTTP_DELETE: return "DELETE";
    case HTTP_PATCH: return "PATCH";
    case HTTP_HEAD: return "HEAD";
    case HTTP_OPTIONS: return "OPTIONS";
    default: return "OTHER";
  }
}

static void handleApi() {
  const std::string method = methodName(server.method());
  const std::string path = server.uri().c_str();
  const String bodyS = server.hasArg("plain") ? server.arg("plain") : String();
  const std::string body(bodyS.c_str(), bodyS.length());
  const std::string auth = server.header("Authorization").c_str();
  const HttpReply r = apiHandle(*gApp, *gPlatform, method, path, body, auth, millis());
  for (const auto &h : r.headers) server.sendHeader(h.first.c_str(), h.second.c_str());
  server.send_P(r.status, r.contentType.c_str(), r.body.data(), r.body.size());   // binary-safe (the frame)
}

static void handleFile() {
  String path = server.uri();
  if (server.method() != HTTP_GET && server.method() != HTTP_HEAD) {
    server.send(405, "text/plain", "method not allowed");
    return;
  }
  if (path.indexOf("..") >= 0) {
    server.send(400, "text/plain", "bad path");
    return;
  }
  if (path.endsWith("/")) path += "index.html";
  // Never serve the settings file (it holds the secrets) or its siblings as static files.
  if (path.startsWith("/settings")) {
    server.send(404, "text/plain", "not found");
    return;
  }
  const char *type = contentTypeFor(path);
  String real;
  if (storageMounted() && LittleFS.exists(path + ".gz")) real = path + ".gz";   // streamFile adds Content-Encoding
  else if (storageMounted() && LittleFS.exists(path)) real = path;
  if (real.length()) {
    File f = LittleFS.open(real, "r");
    if (f) {
      server.sendHeader("Cache-Control", "no-cache");   // an uploadfs / update must show up at once
      server.streamFile(f, type);
      f.close();
      return;
    }
  }
  if (path == "/index.html") {
    server.send(200, "text/html; charset=utf-8", FALLBACK_PAGE);
    return;
  }
  server.send(404, "text/plain", "not found");
}

static void handleAny() {
  if (server.uri().startsWith("/api/")) handleApi();
  else handleFile();
}

static void startMdns() {
  MDNS.end();
  const char *host = gApp->settings.get().hostname.c_str();
  if (MDNS.begin(host)) {
    MDNS.addService("http", "tcp", WEB_PORT);
    Serial.printf("web: http://%s.local/ (mDNS)\n", host);
  } else {
    Serial.println("web: mDNS failed to start (use the IP address)");
  }
}

void webBegin(App *app, Platform *platform) {
  gApp = app;
  gPlatform = platform;
}

void webLoop() {
  if (!gApp || !gPlatform || netPortalOpen()) return;
  if (!netConnected()) return;
  if (!running) {
    static const char *headers[] = {"Authorization"};
    server.collectHeaders(headers, 1);
    server.onNotFound(handleAny);
    server.begin();
    running = true;
    Serial.printf("web: setup page on port %u\n", (unsigned)WEB_PORT);
  }
  if (mdnsForConnect != netConnectCount()) {   // (re)start mDNS after every (re)connect
    mdnsForConnect = netConnectCount();
    startMdns();
  }
  server.handleClient();
}

void webHostnameChanged() {
  if (running && netConnected()) startMdns();
}

bool webRunning() { return running; }
