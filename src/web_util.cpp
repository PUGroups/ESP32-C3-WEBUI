#include "app.h"

AsyncWebServer server(80);

bool deleteRecursive(String path) {
    File root = LittleFS.open(path);
    if (!root) return false;
    if (!root.isDirectory()) {
        root.close();
        return LittleFS.remove(path);
    }
    File file = root.openNextFile();
    while (file) {
        String filePath = path + "/" + file.name();
        if (file.isDirectory()) { file.close(); deleteRecursive(filePath); }
        else { file.close(); LittleFS.remove(filePath); }
        file = root.openNextFile();
    }
    root.close();
    return LittleFS.rmdir(path);
}

// --- Path / Param Helpers ---
// المسار يجب أن يبدأ بـ / ولا يحتوي على ..
bool validPath(const String& p) {
    return p.length() > 0 && p[0] == '/' && p.indexOf("..") < 0;
}
bool getPathParam(AsyncWebServerRequest *request, const char* name, String& out) {
    if (!request->hasParam(name)) return false;
    out = request->getParam(name)->value();
    return validPath(out);
}
bool collectBody(AsyncWebServerRequest *request, uint8_t *data, size_t len, size_t index, size_t total, size_t maxBytes) {
    if (total == 0 || total > maxBytes) { if (index == 0) request->send(413); return false; }
    if (index == 0) {
        request->_tempObject = malloc(total + 1);
        if (!request->_tempObject) { request->send(500); return false; }
    }
    char* buf = (char*)request->_tempObject;
    if (!buf) return false;
    if (index + len > total) { request->send(400); return false; }
    if (len > 0) memcpy(buf + index, data, len);
    if (index + len < total) return false;
    buf[total] = 0;
    return true;
}
