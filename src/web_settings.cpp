#include "app.h"
#include "mqtt_ha.h"

// --- Hardware Usage Functions ---

char* RamUsage(char* buffer, size_t bufferSize) {
    float totalHeap = ESP.getHeapSize();
    float freeHeap = ESP.getFreeHeap();
    float usagePercentage = ((totalHeap - freeHeap) / totalHeap) * 100.0;
    snprintf(buffer, bufferSize, "%.1f", usagePercentage);
    return buffer;
}

char* StorageUsage(char* buffer, size_t bufferSize) {
    size_t total = LittleFS.totalAll();
    size_t used = LittleFS.usedAll();
    if (total == 0) {
        snprintf(buffer, bufferSize, "0.0");
        return buffer;
    }
    float usagePercentage = ((float)used / (float)total) * 100.0;
    snprintf(buffer, bufferSize, "%.1f", usagePercentage);
    return buffer;
}

// --- MQTT ---
void mqttTelemetry(JsonDocument& d) {
  char tb[16]; snprintf(tb, sizeof(tb), "%.1f", (double)temperatureRead());
  d["temp"] = atof(tb); d["rssi"] = WiFi.RSSI(); d["heap"] = ESP.getFreeHeap(); d["uptime"] = uptimeSec(); d["ip"] = WiFi.localIP().toString();
}
void mqttRestartRequested() { logPrintf("Restart requested over MQTT\n"); restartPending = true; }
// قراءة الإعدادات وحفظها وحالة الجهاز
void setupSettingsApi() {
  // --- Settings SAVE APIs ---
  auto saveHandler = [](AsyncWebServerRequest *request, uint8_t *data, size_t len, size_t index, size_t total, int type) {
    if (!isAdminToken(request)) { if (index == 0) request->send(401); return; }
    if (!collectBody(request, data, len, index, total, 2048)) return;
    JsonDocument doc;
    if (deserializeJson(doc, (const char*)request->_tempObject, total)) { request->send(400); return; }
    if (type == 0) { // WiFi
      CfgLock _lk;
      if (doc["nets"].is<JsonArray>()) {          // قائمة الشبكات المحفوظة (الأولى تُنسخ للحقول القديمة)
        JsonDocument nd; JsonArray out = nd.to<JsonArray>();
        for (JsonObject n : doc["nets"].as<JsonArray>()) {
          const char* ss = n["ssid"] | ""; const char* pw = n["pass"] | "";
          if (!*ss || strlen(ss) > 32 || strlen(pw) > 63 || (int)out.size() >= MAX_NETS) continue;
          JsonObject o = out.add<JsonObject>(); o["ssid"] = ss; o["pass"] = pw;
        }
        if (!writeJsonAtomic(NETS_FILE, nd)) { request->send(500); return; }
        doc["ssid"] = out.size() ? (const char*)(out[0]["ssid"] | "") : "";
        doc["pass"] = out.size() ? (const char*)(out[0]["pass"] | "") : "";
      }
      if (!updateOrCreateJson("/settings.json", "0_Obj.wifi.mode", doc["mode"]) ||
          !updateOrCreateJson("/settings.json", "0_Obj.wifi.ssid", doc["ssid"]) ||
          !updateOrCreateJson("/settings.json", "0_Obj.wifi.pass", doc["pass"]) ||
          !updateOrCreateJson("/settings.json", "0_Obj.wifi.ap_ssid", doc["ap_ssid"]) ||
          !updateOrCreateJson("/settings.json", "0_Obj.wifi.ap_pass", doc["ap_pass"])) {
        request->send(400); return;
      }
      wifiApplyPending = true; // يُطبَّق في loop() بعد إرسال الرد
    } else if (type == 1) { // Comm
      CfgLock _lk;
      if (doc["localhost"].is<const char*>()) {
        if (!validHost(String(doc["localhost"].as<const char*>()))) { request->send(400); return; }
        String nh = doc["localhost"].as<const char*>(); if (nh.endsWith(".local")) nh.remove(nh.length() - 6);
        bool changed = nh != String(hostname_);
        if (!updateOrCreateJson("/settings.json", "0_Obj.localhost", doc["localhost"])) { request->send(400); return; }
        mdnsApplyPending = true;                       // يُحدَّث mDNS فورًا
        if (changed) restartAt = millis() + 1500;      // وعند تغيّر الاسم: حفظ ثم إعادة تشغيل نظيفة
      }
      if (doc["host"].is<const char*>() && !updateOrCreateJson("/settings.json", "0_Obj.internethost", doc["host"])) {
        request->send(400); return;
      }
    } else if (type == 2) { // Pin
      String ps = doc["pin"].is<const char*>() ? String(doc["pin"].as<const char*>()) : String(doc["pin"] | -1L);
      long pn; ps.trim();
      if (!parseLongStrict(ps, pn) || !validResetPin(pn)) { request->send(400, "application/json", "{\"error\":\"bad pin\"}"); return; }
      ps = String(pn);
      if (!updateOrCreateJson("/settings.json", "0_Obj.pinreset", ps.c_str())) { request->send(500); return; }
      strlcpy(pinreset, ps.c_str(), sizeof(pinreset));      // يسري فورًا بلا إعادة تشغيل
    } else if (type == 3) { // Pass
      const char* ap = doc["ap"].is<const char*>() ? doc["ap"].as<const char*>() : "";
      const char* up = doc["up"].is<const char*>() ? doc["up"].as<const char*>() : "";
      const char* em = doc["em"].is<const char*>() ? doc["em"].as<const char*>() : "";
      if (!*ap && !*up && !*em) { request->send(400); return; }
      if (!strcmp(ap, DEF_ADMIN) || !strcmp(up, DEF_USER) || !strcmp(em, DEF_EM)) { request->send(400, "application/json", "{\"error\":\"default\"}"); return; }
      if ((*ap && strlen(ap) > 64) || (*up && strlen(up) > 64)) { request->send(400); return; }
      if (*em && (strlen(em) < 4 || strlen(em) > 31)) { request->send(400); return; }
      CfgLock _lk;
      char newTok[33] = "";
      if (*ap) {
        char hp[97];
        if (!hashPassword(ap, hp, sizeof(hp)) || !updateOrCreateJson("/users.json", "0_Obj.password", hp)) {
          request->send(500); return;
        }
        generateToken(newTok, sizeof(newTok));            // الجلسات القديمة تسقط، وصاحب الطلب يستلم رمزًا جديدًا
        sessionDropRoles(ROLE_ADMIN);
        sessionAdd(newTok, ROLE_ADMIN);
      }
      if (*up) {
        char hp[97];
        if (!hashPassword(up, hp, sizeof(hp)) || !updateOrCreateJson("/users.json", "1_Obj.password", hp)) {
          request->send(500); return;
        }
        sessionDropRoles(ROLE_USER);
      }
      if (*em) {
        char hk[97];
        if (!hashPassword(em, hk, sizeof(hk))) { request->send(500); return; }
        if (!writeFileAtomic("/em_key", hk, strlen(hk))) { request->send(500); return; }
        portENTER_CRITICAL(&authMux);
        strlcpy(access_key, hk, sizeof(access_key));
        generateToken(emSess, sizeof(emSess));
        portEXIT_CRITICAL(&authMux);
      }
      if (newTok[0]) {
        char res[64]; snprintf(res, sizeof(res), "{\"token\":\"%s\"}", newTok);
        request->send(200, "application/json", res);
        return;
      }
    }
    request->send(200);
  };

  server.on("/settings/save_wifi", HTTP_POST, [](AsyncWebServerRequest* r){}, NULL, [saveHandler](AsyncWebServerRequest* r, uint8_t* d, size_t l, size_t i, size_t t){ saveHandler(r,d,l,i,t,0); });
  server.on("/settings/save_comm", HTTP_POST, [](AsyncWebServerRequest* r){}, NULL, [saveHandler](AsyncWebServerRequest* r, uint8_t* d, size_t l, size_t i, size_t t){ saveHandler(r,d,l,i,t,1); });
  server.on("/settings/save_pin", HTTP_POST, [](AsyncWebServerRequest* r){}, NULL, [saveHandler](AsyncWebServerRequest* r, uint8_t* d, size_t l, size_t i, size_t t){ saveHandler(r,d,l,i,t,2); });
  server.on("/settings/save_pass", HTTP_POST, [](AsyncWebServerRequest* r){}, NULL, [saveHandler](AsyncWebServerRequest* r, uint8_t* d, size_t l, size_t i, size_t t){ saveHandler(r,d,l,i,t,3); });

  // --- Settings GET APIs ---
  
  server.on("/settings/get_stat", HTTP_GET, [](AsyncWebServerRequest *request){
    if(wifiIsWorking) {
       request->send(503);
    } else if (WiFi.status() != WL_CONNECTED) {
       JsonDocument doc;
       doc["ip"] = WiFi.softAPIP().toString();
       String output; serializeJson(doc, output);
       request->send(200, "application/json", output);
    } else {
       JsonDocument doc;
       doc["ssid"] = WiFi.SSID();
       doc["ip"] = WiFi.localIP().toString();
       doc["status"] = "CONNECTED";
       doc["rssi"] = WiFi.RSSI();
       String output; serializeJson(doc, output);
       request->send(200, "application/json", output);
    }
  });
  
  server.on("/settings/scan_wifi", HTTP_GET, [](AsyncWebServerRequest *request){
    if(wifiIsWorking) {
       request->send(503);
    } else {
    int n = WiFi.scanComplete();
    if(n == WIFI_SCAN_FAILED) {        // لم يبدأ مسح بعد
       WiFi.scanNetworks(true);
       request->send(202);
    } else if(n == WIFI_SCAN_RUNNING) { // المسح جارٍ، لا تلغِه
       request->send(202);
    } else {
       JsonDocument doc;
       JsonArray root = doc.to<JsonArray>();
       for (int i = 0; i < n; ++i) {
         JsonObject net = root.add<JsonObject>();
         net["ssid"] = WiFi.SSID(i);
         net["rssi"] = WiFi.RSSI(i);
         net["secure"] = (WiFi.encryptionType(i) != WIFI_AUTH_OPEN);
       }
       WiFi.scanDelete();
       WiFi.scanNetworks(true);
       String output; serializeJson(doc, output);
       request->send(200, "application/json", output);
    }
    }
  });
  
  server.on("/settings/get_wifi", HTTP_GET, [](AsyncWebServerRequest *request){
    if (!isAdminToken(request)) { request->send(401); return; }
    char m[33] = "", ap_s[33] = "", ap_p[65] = "";
    getJson("/settings.json", "0_Obj.wifi.mode", m, sizeof(m));
    getJson("/settings.json", "0_Obj.wifi.ap_ssid", ap_s, sizeof(ap_s));
    getJson("/settings.json", "0_Obj.wifi.ap_pass", ap_p, sizeof(ap_p));
    JsonDocument nd; loadNets(nd);
    JsonDocument r; r["mode"] = m; r["ap_ssid"] = ap_s; r["ap_pass"] = ap_p; r["nets"] = nd;
    String res; serializeJson(r, res);
    request->send(200, "application/json", res);
  });

  server.on("/settings/get_mqtt", HTTP_GET, [](AsyncWebServerRequest *request){
    if (!isAdminToken(request)) { request->send(401); return; }
    JsonDocument c, d; mqttLoad(c);
    d["en"] = c["en"] | false; d["host"] = c["host"] | ""; d["port"] = c["port"] | 1883; d["user"] = c["user"] | "";
    d["hasPass"] = *(c["pass"] | "") != 0;                       // كلمة المرور لا تُعاد أبدًا
    d["disc"] = c["disc"] | true; d["ctl"] = c["ctl"] | true;
    d["state"] = (const char*)mqttc_state(); d["base"] = mqttc_base();
    String res; serializeJson(d, res);
    request->send(200, "application/json", res);
  });
  server.on("/settings/save_mqtt", HTTP_POST, [](AsyncWebServerRequest *request){}, NULL,
  [](AsyncWebServerRequest *request, uint8_t *data, size_t len, size_t index, size_t total) {
    if (!isAdminToken(request)) { if (index == 0) request->send(401); return; }
    if (!collectBody(request, data, len, index, total, 512)) return;
    JsonDocument d, out;
    if (deserializeJson(d, (const char*)request->_tempObject, total) || !d.is<JsonObject>() || !mqttClean(d.as<JsonObjectConst>(), out)) { request->send(400); return; }
    if (!writeJsonAtomic(MQTT_FILE, out)) { request->send(500); return; }
    mqttc_reload();
    request->send(200);
  });

  server.on("/settings/get_comm", HTTP_GET, [](AsyncWebServerRequest *request){
    if (!isAnyToken(request)) { request->send(401); return; }
    char l[40] = "", h[65] = "";
    getJson("/settings.json", "0_Obj.localhost", l, sizeof(l));
    getJson("/settings.json", "0_Obj.internethost", h, sizeof(h));
    JsonDocument d; d["localhost"] = l; d["host"] = h;
    String res; serializeJson(d, res);
    request->send(200, "application/json", res);
  });

  server.on("/settings/get_pin", HTTP_GET, [](AsyncWebServerRequest *request){
    if (!isAnyToken(request)) { request->send(401); return; }
    char p[33] = "";
    getJson("/settings.json", "0_Obj.pinreset", p, sizeof(p));
    JsonDocument d; d["pin"] = p;
    String res; serializeJson(d, res);
    request->send(200, "application/json", res);
  });

  server.on("/settings/get_pass", HTTP_GET, [](AsyncWebServerRequest *request){
    if (isAdminToken(request)) {
        char ap[97] = "", up[97] = "";
        bool hasAp = getJson("/users.json", "0_Obj.password", ap, sizeof(ap)) && ap[0] != '\0';
        bool hasUp = getJson("/users.json", "1_Obj.password", up, sizeof(up)) && up[0] != '\0';
        bool hasEm = LittleFS.exists("/em_key");
        JsonDocument d; d["hasAp"] = hasAp; d["hasUp"] = hasUp; d["hasEm"] = hasEm;
        d["ap"] = ""; d["up"] = ""; d["em"] = "";
        char ek[97];
        portENTER_CRITICAL(&authMux);
        strlcpy(ek, access_key, sizeof(ek));
        portEXIT_CRITICAL(&authMux);
        d["defAp"] = verifyPassword("admin123", ap); d["defUp"] = verifyPassword("user123", up); d["defEm"] = verifyPassword("1234", ek);   // ما زالت افتراضية؟
        String res; serializeJson(d, res);
        request->send(200, "application/json", res);
    } else { request->send(401); }
  });

  server.on("/hdusage", HTTP_GET, [](AsyncWebServerRequest *request){
    if (!isAnyToken(request)) { request->send(401); return; }
    char r[16], s[16];
    RamUsage(r, 16); StorageUsage(s, 16);
    int wp; const char* wr = wakeReason(&wp);
    JsonDocument d;
    d["RamUsage"] = r; d["StorageUsage"] = s; d["Version"] = FW_VERSION;
    d["Uptime"] = uptimeSec();
    char tb[16]; snprintf(tb, sizeof(tb), "%.1f", (double)temperatureRead());
    d["Temp"] = atof(tb);
    d["Wake"] = wr; d["WakePin"] = wp;
    d["RolledBack"] = otaRolledBack; d["Trial"] = otaTrial;
    String res; serializeJson(d, res);
    request->send(200, "application/json", res);
  });
}

// النسخ الاحتياطي وإعادة التشغيل والنوم
void setupBackupApi() {
  // --- نسخة احتياطية (admin فقط): تنزيل واستعادة settings.json و users.json و wifi_nets.json ---
  server.on("/settings/backup", HTTP_GET, [](AsyncWebServerRequest *request) {
    if (!isAdminToken(request)) { request->send(401); return; }
    JsonDocument doc, stDoc, usDoc, netDoc;
    doc["version"] = 1;
    {
      CfgLock _lk;
      File f = LittleFS.open("/settings.json", "r");
      if (f) { deserializeJson(stDoc, f); f.close(); }
      if (!stDoc.is<JsonArray>()) stDoc.to<JsonArray>();
      f = LittleFS.open("/users.json", "r");
      if (f) { deserializeJson(usDoc, f); f.close(); }
      if (!usDoc.is<JsonArray>()) usDoc.to<JsonArray>();
      doc["settings"] = stDoc;
      doc["users"] = usDoc;
      f = LittleFS.open(NETS_FILE, "r");
      if (f) {
        if (!deserializeJson(netDoc, f) && netDoc.is<JsonArray>()) doc["nets"] = netDoc;
        f.close();
      }
      f = LittleFS.open("/em_key", "r");
      if (f) {
        String k = f.readString(); k.trim(); f.close();
        if (k.length()) doc["em_key"] = k;
      }
      JsonDocument mq; if (mqttLoad(mq)) doc["mqtt"] = mq;
    }
    String out; serializeJson(doc, out);
    AsyncWebServerResponse *response = request->beginResponse(200, "application/json", out);
    response->addHeader("Content-Disposition", "attachment; filename=esp32-backup.json");
    request->send(response);
  });

  server.on("/settings/restore", HTTP_POST, [](AsyncWebServerRequest *request){}, NULL,
  [](AsyncWebServerRequest *request, uint8_t *data, size_t len, size_t index, size_t total) {
    if (!isAdminToken(request)) { if (index == 0) request->send(401); return; }
    if (!collectBody(request, data, len, index, total, 4096)) return;

    JsonDocument doc;
    if (deserializeJson(doc, (const char*)request->_tempObject, total)) { request->send(400, "application/json", "{\"error\":\"invalid json\"}"); return; }
    JsonArray st = doc["settings"].as<JsonArray>();
    JsonArray us = doc["users"].as<JsonArray>();
    bool valid = !st.isNull() && st.size() >= 1 && st[0].is<JsonObject>()
              && !us.isNull() && us.size() >= 2
              && us[0]["username"].is<const char*>() && us[0]["password"].is<const char*>()
              && us[1]["username"].is<const char*>() && us[1]["password"].is<const char*>();
    if (!valid) { request->send(400, "application/json", "{\"error\":\"invalid backup\"}"); return; }

    // تعمية كلمات المرور إن كانت من نسخة قديمة غير معمّاة
    char ha[97] = "", hu[97] = "";
    const char* p0 = us[0]["password"].as<const char*>();
    const char* p1 = us[1]["password"].as<const char*>();
    if (strncmp(p0, "sha256$", 7) != 0) {
      if (!*p0 || !hashPassword(p0, ha, sizeof(ha))) { request->send(400, "application/json", "{\"error\":\"invalid backup\"}"); return; }
      us[0]["password"] = (const char*)ha;
    }
    if (strncmp(p1, "sha256$", 7) != 0) {
      if (!*p1 || !hashPassword(p1, hu, sizeof(hu))) { request->send(400, "application/json", "{\"error\":\"invalid backup\"}"); return; }
      us[1]["password"] = (const char*)hu;
    }

    // تحقق من مفتاح الطوارئ قبل أي كتابة، كي لا تُطبَّق نسخة نصفها مرفوض
    char hk[97] = "";
    const char* ek = doc["em_key"].is<const char*>() ? doc["em_key"].as<const char*>() : "";
    if (*ek) {
      bool hashed = strncmp(ek, "sha256$", 7) == 0;
      if (hashed ? strlen(ek) >= sizeof(hk) : (strlen(ek) < 4 || strlen(ek) > 31 || !hashPassword(ek, hk, sizeof(hk)))) {
        request->send(400, "application/json", "{\"error\":\"invalid backup\"}"); return;
      }
      if (hashed) strlcpy(hk, ek, sizeof(hk));
    }

    {
      CfgLock _lk;
      if (!writeJsonAtomic("/settings.json", st) || !writeJsonAtomic("/users.json", us)) { request->send(500); return; }
      if (doc["nets"].is<JsonArray>()) {
        JsonDocument nd; JsonArray out = nd.to<JsonArray>();
        for (JsonObject n : doc["nets"].as<JsonArray>()) {
          const char* ss = n["ssid"] | ""; const char* pw = n["pass"] | "";
          if (!*ss || strlen(ss) > 32 || strlen(pw) > 63 || (int)out.size() >= MAX_NETS) continue;
          JsonObject o = out.add<JsonObject>(); o["ssid"] = ss; o["pass"] = pw;
        }
        if (!writeJsonAtomic(NETS_FILE, nd)) { request->send(500); return; }
      } else if (LittleFS.exists(NETS_FILE)) {
        LittleFS.remove(NETS_FILE);
      }
      if (doc["mqtt"].is<JsonObject>()) {
        JsonDocument mq;
        if (mqttClean(doc["mqtt"].as<JsonObjectConst>(), mq) && !writeJsonAtomic(MQTT_FILE, mq)) { request->send(500); return; }
      }
      if (hk[0] && !writeFileAtomic("/em_key", hk, strlen(hk))) { request->send(500); return; }
    }

    request->send(200, "application/json", "{\"ok\":true}");
    restartPending = true;
  });

  // --- إعادة التشغيل (admin) ---
  server.on("/settings/restart", HTTP_POST, [](AsyncWebServerRequest *request) {
    if (!isAdminToken(request)) { request->send(401); return; }
    logPrintf("Restart requested\n");
    request->send(200, "application/json", "{\"ok\":true}");
    restartPending = true;
  });

  // --- النوم العميق (admin): /settings/sleep?secs=60&pins=0,3&level=1 ---
  server.on("/settings/sleep", HTTP_POST, [](AsyncWebServerRequest *request) {
    if (!isAdminToken(request)) { request->send(401); return; }
    long secsL = 0, levelL = 1;
    if (request->hasParam("secs")) {
      if (!parseLongStrict(request->getParam("secs")->value(), secsL) || secsL < 0 || secsL > 30L * 86400L) {
        request->send(400, "application/json", "{\"error\":\"bad_args\"}"); return;
      }
    }
    if (request->hasParam("level")) {
      if (!parseLongStrict(request->getParam("level")->value(), levelL) || (levelL != 0 && levelL != 1)) {
        request->send(400, "application/json", "{\"error\":\"bad_args\"}"); return;
      }
    }
    uint32_t mask = 0;
    if (request->hasParam("pins")) {
      String pins = request->getParam("pins")->value();
      if (pins.length() > 0) {
        for (int i = 0; i < (int)pins.length(); ) {
          int j = pins.indexOf(',', i); if (j < 0) j = pins.length();
          long n = -1;
          if (j <= i || !parseLongStrict(pins.substring(i, j), n) || n < 0 || n > 5) {
            request->send(400, "application/json", "{\"error\":\"bad_args\"}"); return;
          }
          mask |= 1u << (uint32_t)n;
          i = j + 1;
        }
      }
    }
    if (!requestDeepSleep((uint32_t)secsL, mask, (int)levelL)) { request->send(400, "application/json", "{\"error\":\"bad_args\"}"); return; }
    request->send(200, "application/json", "{\"ok\":true}");
  });
}
