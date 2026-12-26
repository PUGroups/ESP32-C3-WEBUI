#include "app.h"
#include "drv_loader.h"
#include "history.h"

// مسار صفحة اللوحة: /ui/<name>.html بأحرف آمنة فقط
static bool validUiPage(const String& p) {
  if (p.length() < 9 || p.length() > 39 || !p.startsWith("/ui/") || !p.endsWith(".html") || p.indexOf("..") >= 0) return false;
  for (size_t i = 0; i < p.length(); i++) {
    char c = p[i];
    if (!(isalnum((unsigned char)c) || c == '_' || c == '-' || c == '.' || c == '/')) return false;
  }
  return true;
}

// السكريبتات والدرايفرات واللوحات والسجل
void setupScriptsApi() {
  // --- السكريبتات (Lua) ---
  server.on("/script/list", HTTP_GET, [](AsyncWebServerRequest *request) {
    if (!isAdminToken(request)) { request->send(401); return; }
    request->send(200, "application/json", luaeng_list_json());
  });

  server.on("/script/run", HTTP_POST, [](AsyncWebServerRequest *request){}, NULL,
  [](AsyncWebServerRequest *request, uint8_t *data, size_t len, size_t index, size_t total) {
    // الجسم = نص السكريبت الخام، والاسم في ?name=
    if (!isAdminToken(request)) { if (index == 0) request->send(401); return; }
    if (!collectBody(request, data, len, index, total, 8192)) return;
    char* buf = (char*)request->_tempObject;
    const char* name = request->hasParam("name") ? request->getParam("name")->value().c_str() : "";
    if (!luaeng_valid_name(name)) { request->send(400, "application/json", "{\"ok\":false}"); return; }
    if (request->hasParam("lib") && request->getParam("lib")->value() == "1") {   // حفظ مكتبة require بلا تشغيل
      bool okLib = luaeng_save_lib(name, buf, total);
      request->send(okLib ? 200 : 500, "application/json", okLib ? "{\"ok\":true}" : "{\"ok\":false}");
      return;
    }
    bool save = request->hasParam("save") && request->getParam("save")->value() == "1";
    String page = request->hasParam("page") ? request->getParam("page")->value() : String("");
    if (page.length() && !validUiPage(page)) { request->send(400, "application/json", "{\"ok\":false}"); return; }
    if (save && !luaeng_save(name, buf, total, page.c_str())) { request->send(500, "application/json", "{\"ok\":false}"); return; }
    bool ok = luaeng_run(name, buf, total);
    request->send(ok ? 200 : 503, "application/json", ok ? "{\"ok\":true}" : "{\"ok\":false}");
  });

  // ---- الدرايفرات الموقّعة (.drv) ----
  server.on("/drv/mode", HTTP_GET, [](AsyncWebServerRequest* r) {
    if (!isAnyToken(r)) { r->send(401); return; }
    JsonDocument d; d["mode"] = drv_get_mode(); d["exec"] = drv_exec_available();
    String out; serializeJson(d, out);
    r->send(200, "application/json", out);
  });
  server.on("/drv/mode", HTTP_POST, [](AsyncWebServerRequest* r) {
    if (!isAdminToken(r)) { r->send(401); return; }
    const AsyncWebParameter* p = r->hasParam("mode") ? r->getParam("mode") : nullptr;
    bool ok = p && drv_set_mode(p->value().c_str());
    r->send(ok ? 200 : 400, "application/json", ok ? "{\"ok\":true}" : "{\"ok\":false,\"error\":\"bad mode\"}");
  });
  server.on("/drv/list", HTTP_GET, [](AsyncWebServerRequest *request) {
    if (!isAdminToken(request)) { request->send(401); return; }
    request->send(200, "application/json", drv_list_json());
  });
  server.on("/drv/install", HTTP_POST, [](AsyncWebServerRequest *request){}, NULL,
  [](AsyncWebServerRequest *request, uint8_t *data, size_t len, size_t index, size_t total) {
    // الجسم = ملف .drv خام (application/octet-stream)؛ يتحقق الفيرموير من التوقيع قبل أي حفظ
    if (!isAdminToken(request)) { if (index == 0) request->send(401); return; }
    if (total == 0 || total > DRV_MAX_FILE) { if (index == 0) request->send(413, "application/json", "{\"ok\":false,\"error\":\"too large\"}"); return; }
    if (index == 0) {
      request->_tempObject = malloc(total);
      if (!request->_tempObject) { request->send(500, "application/json", "{\"ok\":false,\"error\":\"no memory\"}"); return; }
    }
    uint8_t* buf = (uint8_t*)request->_tempObject;
    if (!buf) return;
    if (index + len > total) { request->send(400, "application/json", "{\"ok\":false,\"error\":\"bad chunk\"}"); return; }
    if (len > 0) memcpy(buf + index, data, len);
    if (index + len < total) return;
    String err;
    bool ok = drv_install(buf, total, &err);
    JsonDocument d; d["ok"] = ok; if (!ok) d["error"] = err;
    String out; serializeJson(d, out);
    request->send(ok ? 200 : 400, "application/json", out);
  });
  server.on("/drv/remove", HTTP_POST, [](AsyncWebServerRequest *request) {
    if (!isAdminToken(request)) { request->send(401); return; }
    String n = request->hasParam("name") ? request->getParam("name")->value() : String("");
    String err;
    bool ok = drv_remove(n.c_str(), &err);
    JsonDocument d; d["ok"] = ok; if (!ok) d["error"] = err;
    String out; serializeJson(d, out);
    request->send(ok ? 200 : 400, "application/json", out);
  });

  server.on("/script/files", HTTP_GET, [](AsyncWebServerRequest *request) {
    if (!isAdminToken(request)) { request->send(401); return; }
    request->send(200, "application/json", luaeng_files_json());
  });
  server.on("/script/libs", HTTP_GET, [](AsyncWebServerRequest *request) {
    if (!isAdminToken(request)) { request->send(401); return; }
    request->send(200, "application/json", luaeng_libs_json());
  });
  server.on("/script/dellib", HTTP_POST, [](AsyncWebServerRequest *request) {
    if (!isAdminToken(request)) { request->send(401); return; }
    String n = request->hasParam("name") ? request->getParam("name")->value() : String("");
    bool ok = luaeng_delete_lib(n.c_str());
    request->send(ok ? 200 : 400, "application/json", ok ? "{\"ok\":true}" : "{\"ok\":false}");
  });
  server.on("/script/auto", HTTP_POST, [](AsyncWebServerRequest *request) {
    if (!isAdminToken(request)) { request->send(401); return; }
    String n = request->hasParam("name") ? request->getParam("name")->value() : String("");
    bool on = request->hasParam("on") && request->getParam("on")->value() == "1";
    bool ok = luaeng_set_auto(n.c_str(), on);
    request->send(ok ? 200 : 400, "application/json", ok ? "{\"ok\":true}" : "{\"ok\":false}");
  });
  server.on("/script/delete", HTTP_POST, [](AsyncWebServerRequest *request) {
    if (!isAdminToken(request)) { request->send(401); return; }
    String n = request->hasParam("name") ? request->getParam("name")->value() : String("");
    bool ok = luaeng_delete(n.c_str());
    request->send(ok ? 200 : 400, "application/json", ok ? "{\"ok\":true}" : "{\"ok\":false}");
  });
  server.on("/script/runfile", HTTP_POST, [](AsyncWebServerRequest *request) {
    if (!isAdminToken(request)) { request->send(401); return; }
    String n = request->hasParam("name") ? request->getParam("name")->value() : String("");
    bool ok = luaeng_run_file(n.c_str());
    request->send(ok ? 200 : 400, "application/json", ok ? "{\"ok\":true}" : "{\"ok\":false}");
  });

  server.on("/script/stop", HTTP_POST, [](AsyncWebServerRequest *request) {
    if (!isAdminToken(request)) { request->send(401); return; }
    String n = request->hasParam("name") ? request->getParam("name")->value() : String("");
    bool ok = n == "all" ? (luaeng_stop_all(), true) : luaeng_stop(n.c_str());
    request->send(ok ? 200 : 400, "application/json", ok ? "{\"ok\":true}" : "{\"ok\":false}");
  });

  // --- لوحات الواجهة ---
  server.on("/ui/panels", HTTP_GET, [](AsyncWebServerRequest *request) {
    if (!isAdminToken(request)) { request->send(401); return; }
    request->send(200, "application/json", luaeng_ui_panels_json());
  });
  // سجل القراءات: المسار الأخص أولًا (/history يطابق أيضًا ما تحته)
  server.on("/history/data", HTTP_GET, [](AsyncWebServerRequest *request) {
    if (!isAnyToken(request)) { request->send(401); return; }
    String out;
    if (!request->hasParam("k") || !history_data_json(request->getParam("k")->value().c_str(), out)) { request->send(404); return; }
    request->send(200, "application/json", out);
  });
  server.on("/history", HTTP_GET, [](AsyncWebServerRequest *request) {
    if (!isAnyToken(request)) { request->send(401); return; }
    request->send(200, "application/json", history_list_json());
  });
  server.on("/ui/poll", HTTP_GET, [](AsyncWebServerRequest *request) {
    if (!isAdminToken(request)) { request->send(401); return; }
    uint32_t since = request->hasParam("since") ? strtoul(request->getParam("since")->value().c_str(), NULL, 10) : 0;
    request->send(200, "application/json", luaeng_ui_poll_json(since));
  });
  server.on("/ui/event", HTTP_POST, [](AsyncWebServerRequest *request){}, NULL,
  [](AsyncWebServerRequest *request, uint8_t *data, size_t len, size_t index, size_t total) {
    if (!isAdminToken(request)) { if (index == 0) request->send(401); return; }
    if (index != 0 || len != total || total > 46) { if (index == 0) request->send(413); return; }
    if (!request->hasParam("p") || !request->hasParam("n")) { request->send(400); return; }
    long panel = -1;
    if (!parseLongStrict(request->getParam("p")->value(), panel)) { request->send(400, "application/json", "{\"ok\":false}"); return; }
    char val[48]; memcpy(val, data, len); val[len] = 0;
    bool ok = luaeng_ui_event((int)panel, request->getParam("n")->value().c_str(), val);
    request->send(ok ? 200 : 400, "application/json", ok ? "{\"ok\":true}" : "{\"ok\":false}");
  });
}
