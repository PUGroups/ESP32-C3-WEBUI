#include "app.h"
#include <ESPmDNS.h>

char wifimode[33] = "AP";
char wifissid[33] = "ESP32_STA";
char wifipass[65] = "12345678";
char apwifissid[33] = "ESP32_AP";
char apwifipass[65] = "12345678";
char hostname_[33] = "esp32";   // الاسم المحلي: <hostname>.local

// --- WiFi is Working 
volatile bool wifiIsWorking = false;
static bool staLost = false;              // فشل الاتصال بكل الشبكات المحفوظة: نعيد المحاولة دوريًا
static uint32_t staRetryAt = 0;
#define STA_RETRY_MS 120000UL
volatile bool mdnsApplyPending = false;  // إعادة تشغيل mDNS داخل loop() لا داخل callback
volatile bool wifiApplyPending = false; // يُنفَّذ applyWiFi() داخل loop() وليس داخل callback

// اسم المضيف: أحرف صغيرة وأرقام وشرطة فقط (حد DNS)، وإلا esp32
static void cleanHost(char* h) {
  char o[33]; int n = 0;
  for (int i = 0; h[i] && n < 32; i++) { char c = (char)tolower((unsigned char)h[i]); if (isalnum((unsigned char)c) || (c == '-' && n > 0)) o[n++] = c; }
  while (n > 0 && o[n - 1] == '-') n--;
  o[n] = 0; strlcpy(h, n ? o : "esp32", 33);
}
// الاسم المحلي = إعداد «المضيف المحلي» في تبويب الاتصال (مثل esp32.local)
// قيود الاسم المحلي: 1–32 حرفًا من a-z و0-9 والشرطة، بلا شرطة في الأول أو الآخر (يُقبل لاحقة .local وتُحذف)
bool validHost(String h) {
  if (h.endsWith(".local")) h.remove(h.length() - 6);
  int n = h.length();
  if (n < 1 || n > 32 || h[0] == '-' || h[n - 1] == '-') return false;
  for (int i = 0; i < n; i++) { char c = h[i]; if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-')) return false; }
  return true;
}
static void loadHost() {
  char h[40] = "esp32.local"; getJson("/settings.json", "0_Obj.localhost", h, sizeof h);
  char* dot = strchr(h, '.'); if (dot) *dot = 0;          // نحتفظ بالجزء قبل أول نقطة
  cleanHost(h); strlcpy(hostname_, h, sizeof(hostname_));
}
static void startMdns() {
  MDNS.end();
  if (MDNS.begin(hostname_)) { MDNS.addService("http", "tcp", 80); logPrintf("mDNS: http://%s.local\n", hostname_); }
  else logPrintf("mDNS failed\n");
}

// --- Apply WiFi Settings ---

void applyWiFi() {
  wifiIsWorking = true;
  logPrintf("Reconfiguring WiFi...\n");
  WiFi.disconnect();
  WiFi.softAPdisconnect(true);
  delay(500);

  getJson("/settings.json", "0_Obj.wifi.mode", wifimode, sizeof(wifimode));
  getJson("/settings.json", "0_Obj.wifi.ssid", wifissid, sizeof(wifissid));
  getJson("/settings.json", "0_Obj.wifi.pass", wifipass, sizeof(wifipass));
  getJson("/settings.json", "0_Obj.wifi.ap_ssid", apwifissid, sizeof(apwifissid));
  getJson("/settings.json", "0_Obj.wifi.ap_pass", apwifipass, sizeof(apwifipass));
  loadHost();

  staLost = false;
  bool wantSta = (strcmp(wifimode, "STA") == 0 || strcmp(wifimode, "AP_STA") == 0);
  bool wantAp  = !wantSta || strcmp(wifimode, "AP_STA") == 0; // أي قيمة غير معروفة = AP

  WiFi.setHostname(hostname_);
  // اضبط الوضع أولاً ثم شغّل الواجهات
  WiFi.mode(wantSta && wantAp ? WIFI_AP_STA : (wantSta ? WIFI_STA : WIFI_AP));

  if (wantAp) {
    WiFi.softAP(apwifissid, apwifipass);
  }

  if (wantSta) {
    // جرّب الشبكات المحفوظة: الظاهرة في المسح أولاً بترتيب قوة الإشارة. إن لم تنجح أي واحدة → وضع الاسترداد
    JsonDocument nd; loadNets(nd);
    JsonArray arr = nd.as<JsonArray>();
    int cnt = arr.size(); if (cnt > MAX_NETS) cnt = MAX_NETS;
    int order[MAX_NETS], rssi[MAX_NETS]; int seen = 0;
    int found = WiFi.scanNetworks(false, true);
    for (int i = 0; i < cnt; i++) {
      order[i] = i; rssi[i] = -999;
      const char* ss = arr[i]["ssid"] | "";
      for (int k = 0; k < found; k++) if (WiFi.SSID(k) == ss) { rssi[i] = WiFi.RSSI(k); seen++; break; }
    }
    WiFi.scanDelete();
    for (int i = 1; i < cnt; i++)                       // ترتيب إدراج بسيط بحسب rssi تنازلياً
      for (int j = i; j > 0 && rssi[order[j]] > rssi[order[j - 1]]; j--) { int t = order[j]; order[j] = order[j - 1]; order[j - 1] = t; }
    for (int i = 0; i < cnt && WiFi.status() != WL_CONNECTED; i++) {
      int k = order[i];
      if (seen > 0 && rssi[k] == -999) continue;         // غير ظاهرة: تخطَّها إن ظهرت غيرها
      const char* ss = arr[k]["ssid"] | ""; const char* pw = arr[k]["pass"] | "";
      if (!*ss) continue;
      logPrintf("WiFi: trying %s\n", ss);
      WiFi.begin(ss, pw);
      for (int a = 0; a < 20 && WiFi.status() != WL_CONNECTED; a++) delay(500);   // حتى 10 ثوانٍ لكل شبكة
      if (WiFi.status() != WL_CONNECTED) WiFi.disconnect();
    }
    staLost = WiFi.status() != WL_CONNECTED && cnt > 0;
    staRetryAt = millis() + STA_RETRY_MS;
    if (WiFi.status() != WL_CONNECTED && !wantAp) {
      logPrintf("STA failed on all saved networks, reverting to recovery mode\n");
      WiFi.mode(WIFI_AP);
      WiFi.softAP("RECOVERY_MODE", "12345678");
    }
  }
  startMdns();
  if (WiFi.status() == WL_CONNECTED) logPrintf("WiFi connected: %s\n", WiFi.localIP().toString().c_str());
  wifiIsWorking = false;
}

// بعد فشل الاتصال (مثل عودة الكهرباء قبل الراوتر): مسح دوري، ولا نعيد الضبط إلا إن ظهرت شبكة محفوظة ولم يكن أحد متصلًا بالـ AP
static void retrySta() {
  if (!staLost || wifiIsWorking || (int32_t)(millis() - staRetryAt) < 0) return;
  staRetryAt = millis() + STA_RETRY_MS;
  if (WiFi.softAPgetStationNum() > 0) return;
  wifiIsWorking = true;
  JsonDocument nd; loadNets(nd);
  int found = WiFi.scanNetworks(false, false);
  bool seen = false;
  for (int k = 0; k < found && !seen; k++)
    for (JsonObjectConst o : nd.as<JsonArrayConst>()) if (WiFi.SSID(k) == (o["ssid"] | "")) { seen = true; break; }
  WiFi.scanDelete();
  wifiIsWorking = false;
  if (seen) { logPrintf("Saved WiFi is back, reconnecting\n"); wifiApplyPending = true; }
}

void netTick() {
  if (mdnsApplyPending) { mdnsApplyPending = false; loadHost(); startMdns(); }
  if (wifiApplyPending) {
    wifiApplyPending = false;
    delay(300); // أمهل الرد 200 وقتاً ليصل قبل إعادة ضبط الواي فاي
    applyWiFi();
  }
  retrySta();
}
