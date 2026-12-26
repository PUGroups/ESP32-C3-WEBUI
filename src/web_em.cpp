#include "app.h"
#include "em.h"           // صفحات الطوارئ المضغوطة (مولَّد من web/*.html)

// صفحات الطوارئ مضغوطة gzip (web/*.html → src/em.h)
static AsyncWebServerResponse* gzPage(AsyncWebServerRequest* r, int code, const uint8_t* data, size_t len) {
  AsyncWebServerResponse* resp = r->beginResponse_P(code, "text/html", data, len);
  resp->addHeader("Content-Encoding", "gzip");
  resp->addHeader("Cache-Control", "no-store");
  return resp;
}

// --- Emergency APIs Setup ---

void EmSetupAPI() {
    server.on("/em", HTTP_GET, [](AsyncWebServerRequest *request) {
        if (isAuthorizedEm(request)) {
            AsyncWebServerResponse *response = gzPage(request, 200, em_html_gz, em_html_gz_len);
            refreshSessionEm(response);
            request->send(response);
        } else {
            // غير مصرّح: اعرض نافذة إدخال المفتاح
            request->send(gzPage(request, 401, em_login_gz, em_login_gz_len));
        }
    });

    // التحقق من مفتاح الطوارئ عبر POST فقط (مع قفل مؤقت بعد 5 محاولات خاطئة ومقارنة ثابتة الزمن)
    server.on("/em/check", HTTP_POST, [](AsyncWebServerRequest *request) {
        static uint8_t fails = 0;
        static uint32_t lockUntil = 0;
        uint32_t now = millis();
        if (lockUntil && (int32_t)(now - lockUntil) < 0) { request->send(429); return; }
        char curKey[97] = "1234";
        loadEmKey();                                   // قد يكون الملف عُدّل من مدير الملفات
        portENTER_CRITICAL(&authMux);
        strlcpy(curKey, access_key, sizeof(curKey));
        portEXIT_CRITICAL(&authMux);
        if (request->hasParam("pass", true) && verifyPassword(request->getParam("pass", true)->value().c_str(), curKey)) {
            fails = 0; lockUntil = 0;
            AsyncWebServerResponse *response = request->beginResponse(200);
            refreshSessionEm(response);
            request->send(response);
            return;
        }
        if (++fails >= 5) { fails = 0; lockUntil = now + 60000; }
        request->send(401);
    });

    server.on("/em/logout", HTTP_POST, [](AsyncWebServerRequest *request) {
        AsyncWebServerResponse *response = request->beginResponse(200);
        response->addHeader("Set-Cookie", "session_key_em=; Max-Age=0; Path=/; HttpOnly; SameSite=Strict");
        request->send(response);
    });

    server.on("/api/list", HTTP_GET, [](AsyncWebServerRequest *request) {
        if (!isAuthorized(request) && !isAuthorizedEm(request)) { request->send(403); return; }
        String path = "/";
        if (request->hasParam("path") && !getPathParam(request, "path", path)) { request->send(400); return; }
        JsonDocument doc;
        const char* PID[3] = { "c", "d", "e" };
        JsonArray parts = doc["parts"].to<JsonArray>();      // أحجام المساحات الثلاث واستعمالها
        for (int i = 0; i < 3; i++) {
            JsonObject o = parts.add<JsonObject>();
            o["id"] = PID[i]; o["label"] = FsRouter::LABEL[i]; o["name"] = FsRouter::NAME[i];
            o["total"] = LittleFS.part(i).totalBytes(); o["used"] = LittleFS.part(i).usedBytes();
        }
        JsonArray files = doc["files"].to<JsonArray>();
        auto addDir = [&](fs::LittleFSFS& fsx, const String& dir, int pi) -> bool {
            File root = fsx.open(dir);
            if (!root || !root.isDirectory()) { if (root) root.close(); return false; }
            File file = root.openNextFile();
            while (file) {
                JsonObject f = files.add<JsonObject>();
                f["name"] = String(file.name());
                f["isDir"] = file.isDirectory();
                f["size"] = file.size();
                f["part"] = PID[pi];
                file.close();
                file = root.openNextFile();
            }
            root.close();
            return true;
        };
        if (path == "/") {                                    // الجذر = الأقراص C: D: E: (تُعرض في em)
            doc["root"] = true;
        } else {
            int pi = FsRouter::partOf(path);
            if (!addDir(LittleFS.part(pi), FsRouter::inner(path), pi)) { request->send(400); return; }
        }
        int cur = path == "/" ? -1 : FsRouter::partOf(path);
        doc["part"] = cur < 0 ? "" : PID[cur];
        doc["total"] = cur < 0 ? LittleFS.totalAll() : LittleFS.part(cur).totalBytes();
        doc["used"] = cur < 0 ? LittleFS.usedAll() : LittleFS.part(cur).usedBytes();
        String output; serializeJson(doc, output);
        AsyncWebServerResponse *response = request->beginResponse(200, "application/json", output);
        if (isAuthorizedEm(request)) {refreshSessionEm(response);}
        request->send(response);
    });

    server.on("/api/upload", HTTP_POST, [](AsyncWebServerRequest *request) {
        if (!isAuthorized(request) && !isAuthorizedEm(request)) { request->send(403); return; }
        uint8_t* st = (uint8_t*)request->_tempObject;
        if (!st || *st != 0) { request->send((st && *st == 1) ? 400 : 500); return; }
        AsyncWebServerResponse *response = request->beginResponse(200);
        if (isAuthorizedEm(request)) {refreshSessionEm(response);}
        request->send(response);
    }, [](AsyncWebServerRequest *request, String filename, size_t index, uint8_t *data, size_t len, bool final) {
        if (!isAuthorized(request) && !isAuthorizedEm(request)) return;
        if (!index) {
            uint8_t* st = (uint8_t*)malloc(1);
            request->_tempObject = st;
            if (!st) return;
            if (!validPath(filename)) { *st = 1; return; }
            for (int i = 1; i < (int)filename.length(); i++)
              if (filename[i] == '/') { String d = filename.substring(0, i); if (!LittleFS.exists(d)) LittleFS.mkdir(d); }
            request->_tempFile = LittleFS.open(filename, "w");
            *st = request->_tempFile ? 0 : 2;
        }
        uint8_t* st = (uint8_t*)request->_tempObject;
        if (!st || *st != 0) return;
        if (request->_tempFile && len > 0 && request->_tempFile.write(data, len) != len) *st = 2;
        if (final && request->_tempFile) request->_tempFile.close();
    });

    server.on("/api/download", HTTP_GET, [](AsyncWebServerRequest *request) {
        if (!isAuthorized(request) && !isAuthorizedEm(request)) { request->send(403); return; }
        String path;
        if (!getPathParam(request, "path", path)) { request->send(400); return; }
        File f = LittleFS.open(path, "r");
        bool ok = f && !f.isDirectory();
        if (f) f.close();
        if (!ok) { request->send(400); return; }
        AsyncWebServerResponse *response = request->beginResponse(LittleFS.of(path), LittleFS.inner(path), "application/octet-stream");
        if (isAuthorizedEm(request)) {refreshSessionEm(response);}
        request->send(response);
    });
    
    server.on("/api/mkdir", HTTP_POST, [](AsyncWebServerRequest *request) {
        if (!isAuthorized(request) && !isAuthorizedEm(request)) { request->send(403); return; }
        String path;
        if (!getPathParam(request, "path", path)) { request->send(400); return; }
        File ex = LittleFS.open(path, "r");
        bool ok = ex ? ex.isDirectory() : LittleFS.mkdir(path);
        if (ex) ex.close();
        AsyncWebServerResponse *response = request->beginResponse(ok ? 200 : 500);
        if (isAuthorizedEm(request)) {refreshSessionEm(response);}
        request->send(response);
    });
    
    server.on("/api/read", HTTP_GET, [](AsyncWebServerRequest *request) {
        if (!isAuthorized(request) && !isAuthorizedEm(request)) { request->send(403); return; }
        String path;
        if (!getPathParam(request, "path", path)) { request->send(400); return; }
        File f = LittleFS.open(path, "r");
        bool ok = f && !f.isDirectory();
        if (f) f.close();
        if (!ok) { request->send(400); return; }
        AsyncWebServerResponse *response = request->beginResponse(LittleFS.of(path), LittleFS.inner(path), "text/plain");
        if (isAuthorizedEm(request)) {refreshSessionEm(response);}
        request->send(response);
    });

    server.on("/api/save", HTTP_POST, [](AsyncWebServerRequest *request) {
        if (!isAuthorized(request) && !isAuthorizedEm(request)) { request->send(403); return; }
        String path;
        if (!getPathParam(request, "path", path) || !request->hasParam("content", true)) { request->send(400); return; }
        for (int i = 1; i < (int)path.length(); i++)      // أنشئ المجلدات الأب إن لم تكن موجودة
          if (path[i] == '/') { String d = path.substring(0, i); if (!LittleFS.exists(d)) LittleFS.mkdir(d); }
        File f = LittleFS.open(path, "w");
        if (!f) { request->send(500); return; }
        const String& content = request->getParam("content", true)->value();
        size_t w = f.write((const uint8_t*)content.c_str(), content.length());
        f.close();
        if (w != content.length()) { request->send(500); return; }
        AsyncWebServerResponse *response = request->beginResponse(200);
        if (isAuthorizedEm(request)) {refreshSessionEm(response);}
        request->send(response);
    });

    server.on("/api/delete", HTTP_DELETE, [](AsyncWebServerRequest *request) {
        if (!isAuthorized(request) && !isAuthorizedEm(request)) { request->send(403); return; }
        String path;
        if (!getPathParam(request, "path", path) || path == "/") { request->send(400); return; }
        bool success = deleteRecursive(path);
        AsyncWebServerResponse *response = request->beginResponse(success ? 200 : 500);
        if (isAuthorizedEm(request)) {refreshSessionEm(response);}
        request->send(response);
    });
    
    server.on("/api/rename", HTTP_POST, [](AsyncWebServerRequest *request) {
        if (!isAuthorized(request) && !isAuthorizedEm(request)) { request->send(403); return; }
        String oldPath, newPath;
        if (!getPathParam(request, "old", oldPath) || !getPathParam(request, "new", newPath)) { request->send(400); return; }
        bool ok = LittleFS.rename(oldPath, newPath);
        AsyncWebServerResponse *response = request->beginResponse(ok ? 200 : 500);
        if (isAuthorizedEm(request)) {refreshSessionEm(response);}
        request->send(response);
    });
    
    server.on("/api/format", HTTP_POST, [](AsyncWebServerRequest *request) {
        if (!isAuthorized(request) && !isAuthorizedEm(request)) { request->send(403); return; }
        luaeng_stop_all();
        delay(50);
        bool ok = false;
        {
          CfgLock _lk;
          String pt = request->hasParam("part") ? request->getParam("part")->value() : "all";
          if (pt == "c" || pt == "d" || pt == "e") ok = LittleFS.format(pt[0] - 'c');
          else ok = LittleFS.format();
          if (ok) seedDefaultFiles();
        }
        if (ok) {
          sessionDropRoles(ROLE_ADMIN | ROLE_USER);
        }
        AsyncWebServerResponse *response = request->beginResponse(ok ? 200 : 500);
        if (isAuthorizedEm(request)) {refreshSessionEm(response);}
        request->send(response);
    });
}

// آخر مسار يُسجَّل
void setupFallback() {
  // Fallback للواجهة المفقودة
  server.onNotFound([](AsyncWebServerRequest *request){
    // فُقد /app/index.html أو أول تشغيل: اعرض نافذة مفتاح الطوارئ بدل 404
    if (request->method() == HTTP_GET && request->url() == "/") request->send(gzPage(request, 200, em_login_gz, em_login_gz_len));
    else request->send(404);
  });
}
