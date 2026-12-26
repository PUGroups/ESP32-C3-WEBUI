#include "app.h"
#include "sha_util.h"
#include <driver/gpio.h>
#include <esp_system.h>

portMUX_TYPE authMux = portMUX_INITIALIZER_UNLOCKED;
char access_key[97] = "1234";     // مفتاح صفحة الطوارئ /em: الافتراضي 1234، ويمكن تغييره من الواجهة أو ملف /em_key
char emSess[33] = "";      // رمز جلسة الطوارئ العشوائي (يُولَّد كل إقلاع) ويوضع في الكوكي بدل المفتاح نفسه

// --- Token Store ---
// حتى MAX_SESSIONS جلسة معًا (هاتف وحاسوب...)؛ عند الامتلاء تسقط الأقدم استعمالًا
#define MAX_SESSIONS 8
struct Session { char tok[33]; uint8_t role; uint32_t seen; };
static Session sessions[MAX_SESSIONS];
static uint32_t sessionClock = 0;
// --- Login lockout & password reset (بزر فيزيائي) ---
static uint8_t  loginFails = 0;
static uint32_t loginLockUntil = 0;
static uint32_t resetWaitUntil = 0;   // != 0 : بانتظار الضغط على الزر
static bool     resetDone = false;
static uint32_t resetDoneAt = 0;
static bool     resetSawHigh = false;
static int      resetPin = -1;

// --- Token & Auth Helpers ---
static bool constTimeEq(const char* a, const char* b) {
    if (!a || !b) return false;
    size_t la = strlen(a), lb = strlen(b);
    uint8_t diff = (uint8_t)(la != lb);
    for (size_t i = 0; i < la; i++) diff |= (uint8_t)(a[i] ^ b[i < lb ? i : 0]);
    return diff == 0;
}

bool parseLongStrict(const String& s, long& out) {
    if (s.length() == 0) return false;
    char* end = nullptr;
    long v = strtol(s.c_str(), &end, 10);
    if (end == s.c_str() || *end != '\0') return false;
    out = v;
    return true;
}

bool hashPassword(const char* plain, char* out, size_t outSz) {
    if (!plain || !out || outSz < 89) return false;
    uint8_t saltBytes[8];
    uint32_t r0 = esp_random(), r1 = esp_random();
    memcpy(saltBytes, &r0, 4);
    memcpy(saltBytes + 4, &r1, 4);
    char salt[17];
    for (int i = 0; i < 8; i++) snprintf(salt + i * 2, 3, "%02x", saltBytes[i]);
    salt[16] = '\0';

    size_t plen = strlen(plain);
    size_t msgLen = 16 + 1 + plen;
    char* msg = (char*)malloc(msgLen + 1);
    if (!msg) return false;
    memcpy(msg, salt, 16);
    msg[16] = ':';
    memcpy(msg + 17, plain, plen);
    uint8_t digest[32];
    bool ok = sha256_once((const uint8_t*)msg, msgLen, digest);
    memset(msg, 0, msgLen);
    free(msg);
    if (!ok) return false;

    char hex[65];
    for (int i = 0; i < 32; i++) snprintf(hex + i * 2, 3, "%02x", digest[i]);
    hex[64] = '\0';
    snprintf(out, outSz, "sha256$%s$%s", salt, hex);
    return true;
}

bool verifyPassword(const char* plain, const char* stored) {
    if (!plain || !stored || !stored[0]) return false;
    if (strncmp(stored, "sha256$", 7) != 0) {
        return constTimeEq(plain, stored); // توافق رجعي مع النسخ القديمة غير المعمّاة
    }
    const char* salt = stored + 7;
    const char* sep = strchr(salt, '$');
    if (!sep) return false;
    size_t saltLen = (size_t)(sep - salt);
    const char* expectedHex = sep + 1;
    if (saltLen == 0 || saltLen > 32 || strlen(expectedHex) != 64) return false;

    size_t plen = strlen(plain);
    size_t msgLen = saltLen + 1 + plen;
    char* msg = (char*)malloc(msgLen + 1);
    if (!msg) return false;
    memcpy(msg, salt, saltLen);
    msg[saltLen] = ':';
    memcpy(msg + saltLen + 1, plain, plen);
    uint8_t digest[32];
    bool ok = sha256_once((const uint8_t*)msg, msgLen, digest);
    memset(msg, 0, msgLen);
    free(msg);
    if (!ok) return false;

    char hex[65];
    for (int i = 0; i < 32; i++) snprintf(hex + i * 2, 3, "%02x", digest[i]);
    hex[64] = '\0';
    return constTimeEq(hex, expectedHex);
}

// الرمز الفارغ مرفوض دائماً (قبل أول تسجيل دخول يكون الرمز فارغاً)
bool sessionOk(AsyncWebServerRequest *request, uint8_t roles, bool drop) {
    if (!request->hasHeader("User_Token")) return false;
    const char* g = request->getHeader("User_Token")->value().c_str();
    if (strlen(g) != 32) return false;
    bool ok = false;
    portENTER_CRITICAL(&authMux);
    for (auto& s : sessions) if (s.role && (s.role & roles) && constTimeEq(s.tok, g)) {
      ok = true;
      if (drop) memset(&s, 0, sizeof(s)); else s.seen = ++sessionClock;
    }
    portEXIT_CRITICAL(&authMux);
    return ok;
}
void sessionAdd(const char* tok, uint8_t role) {
    portENTER_CRITICAL(&authMux);
    Session* pick = &sessions[0];
    for (auto& s : sessions) { if (!s.role) { pick = &s; break; } if (s.seen < pick->seen) pick = &s; }
    strlcpy(pick->tok, tok, sizeof(pick->tok)); pick->role = role; pick->seen = ++sessionClock;
    portEXIT_CRITICAL(&authMux);
}
void sessionDropRoles(uint8_t roles) {
    portENTER_CRITICAL(&authMux);
    for (auto& s : sessions) if (s.role & roles) memset(&s, 0, sizeof(s));
    portEXIT_CRITICAL(&authMux);
}
bool isAdminToken(AsyncWebServerRequest *request) { return sessionOk(request, ROLE_ADMIN); }
bool isAnyToken(AsyncWebServerRequest *request)   { return sessionOk(request, ROLE_ADMIN | ROLE_USER); }

char* generateToken(char* buffer, size_t bufferSize) {
    if (!buffer || bufferSize < 33) return buffer;
    const char alphanum[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789";
    for (int i = 0; i < 32; i++) {
        buffer[i] = alphanum[esp_random() % (sizeof(alphanum) - 1)];
    }
    buffer[32] = '\0';
    return buffer;
}

// --- Emergency Tools Helper ---
static bool hasCookie(AsyncWebServerRequest *request, const char* name) {
  char sess[33];
  portENTER_CRITICAL(&authMux);
  strlcpy(sess, emSess, sizeof(sess));
  portEXIT_CRITICAL(&authMux);
  if (!sess[0] || !request->hasHeader("Cookie")) return false;
  char want[64]; snprintf(want, sizeof(want), "%s=%s", name, sess);
  const char* c = request->header("Cookie").c_str();
  size_t wl = strlen(want);
  for (const char* p = c; (p = strstr(p, want)) != nullptr; p += wl)
    if ((p == c || p[-1] == ' ' || p[-1] == ';') && (p[wl] == 0 || p[wl] == ';')) return true;
  return false;
}
bool isAuthorizedEm(AsyncWebServerRequest *request) {
    return hasCookie(request, "session_key_em");
}

bool isAuthorized(AsyncWebServerRequest *request) {
    return isAdminToken(request);
}

void refreshSessionEm(AsyncWebServerResponse *response) {
    char sess[33];
    portENTER_CRITICAL(&authMux);
    strlcpy(sess, emSess, sizeof(sess));
    portEXIT_CRITICAL(&authMux);
    char c[112]; snprintf(c, sizeof(c), "session_key_em=%s; Max-Age=900; Path=/; HttpOnly; SameSite=Strict", sess);
    response->addHeader("Set-Cookie", c);
}

// --- Password reset (يتطلب ضغط الزر الفيزيائي) ---
bool validResetPin(long p) { return (p >= 0 && p <= 10) || p == 20 || p == 21; }   // 11-17 فلاش، 18-19 USB
static int resetPinNumber() { long p; return parseLongStrict(String(pinreset), p) && validResetPin(p) ? (int)p : 9; }
static bool resetHold = false;            // الدبوس مشترك مع I2C: نطلب ضغطًا مطوّلًا ولا نغيّر وضعه
static uint32_t resetLowSince = 0;

static void doPasswordReset() {
  {
    CfgLock _lk;
    char ha[97], hu[97];
    if (hashPassword("admin123", ha, sizeof(ha))) updateOrCreateJson("/users.json", "0_Obj.password", ha);
    if (hashPassword("user123", hu, sizeof(hu))) updateOrCreateJson("/users.json", "1_Obj.password", hu);
  }
  sessionDropRoles(ROLE_ADMIN | ROLE_USER);
  loginFails = 0; loginLockUntil = 0;
  logPrintf("Passwords reset to defaults\n");
}

void loadEmKey() {
  CfgLock _lk;
  File kf = LittleFS.open("/em_key", "r");
  if (!kf) return;
  String k = kf.readString(); k.trim(); kf.close();
  if ((k.startsWith("sha256$") && k.length() < sizeof(access_key)) || (k.length() >= 4 && k.length() < 32)) {
    portENTER_CRITICAL(&authMux);
    strlcpy(access_key, k.c_str(), sizeof(access_key));
    portEXIT_CRITICAL(&authMux);
  }
}

void resetTick() {
  if (resetWaitUntil) {
    if ((int32_t)(millis() - resetWaitUntil) >= 0) {
      resetWaitUntil = 0;
      logPrintf("Password reset timed out\n");
    } else if (!resetSawHigh) {
      if (gpio_get_level((gpio_num_t)resetPin)) resetSawHigh = true;   // يجب أن يكون الزر غير مضغوط أولاً
    } else if (resetHold) {                                    // خط I2C ينخفض لحظات فقط أثناء النقل؛ الضغط المطوّل وحده يُبقيه منخفضًا
      if (gpio_get_level((gpio_num_t)resetPin)) resetLowSince = 0;
      else if (!resetLowSince) resetLowSince = millis() | 1;
      else if (millis() - resetLowSince >= 2000) { doPasswordReset(); resetWaitUntil = 0; resetDone = true; resetDoneAt = millis(); }
    } else if (digitalRead(resetPin) == LOW) {
      delay(50);
      if (digitalRead(resetPin) == LOW) {
        doPasswordReset();
        resetWaitUntil = 0; resetDone = true; resetDoneAt = millis();
      }
    }
  }
}

// الدخول والخروج وإعادة ضبط كلمة المرور
void setupAuthApi() {
  // --- إعادة ضبط كلمة المرور: تتطلب ضغط الزر الفيزيائي (GPIO من إعداد pinreset) خلال 30 ثانية ---
  server.on("/login/reset_request", HTTP_POST, [](AsyncWebServerRequest *request){
    int pin = resetPinNumber(), use = luaeng_pin_use(pin);
    if (use == 2) { request->send(409, "application/json", "{\"error\":\"pin in use\"}"); return; }   // خرج سكريبت قد يبدو كضغطة زر
    resetPin = pin; resetDone = false; resetSawHigh = false; resetHold = use == 1; resetLowSince = 0;
    resetWaitUntil = millis() + 30000; if (!resetWaitUntil) resetWaitUntil = 1;
    if (!resetHold) pinMode(pin, INPUT_PULLUP);      // إعادة ضبط دبوس I2C من طلب بلا مصادقة تعطّل كل الدرايفرات
    logPrintf("Password reset requested: press GPIO%d within 30s\n", pin);
    char res[64];
    snprintf(res, sizeof(res), "{\"pin\":%d,\"seconds\":30,\"hold\":%s}", pin, resetHold ? "true" : "false");
    request->send(200, "application/json", res);
  });

  // --- Login API --- (بعد /login/reset_request: المكتبة تطابق /login مع كل ما تحته، وأول معالج مسجَّل يفوز)
  server.on("/login", HTTP_POST, [](AsyncWebServerRequest *request){}, NULL,
  [](AsyncWebServerRequest *request, uint8_t *data, size_t len, size_t index, size_t total) {
    if (!collectBody(request, data, len, index, total, 512)) return;
    JsonDocument doc; 
    if (deserializeJson(doc, (const char*)request->_tempObject, total)) { request->send(400); return; }
    const char* u = doc["username"];
    const char* p = doc["password"];
    if (!u || !p) { request->send(400); return; }
    if (loginLockUntil && (int32_t)(millis() - loginLockUntil) < 0) {
      request->send(429, "application/json", "{\"error\":\"locked\"}");
      return;
    }

    char passWord[97] = "", token[33];
    int userIdx = (strcmp(u, "admin") == 0) ? 0 : ((strcmp(u, "user") == 0) ? 1 : -1);

    if (userIdx != -1) {
      char pathP[32];
      snprintf(pathP, sizeof(pathP), "%d_Obj.password", userIdx);

      if (getJson("/users.json", pathP, passWord, sizeof(passWord)) && verifyPassword(p, passWord)) {
        // ترقية تلقائية لأي كلمة مرور قديمة غير معمّاة عند أول دخول ناجح
        if (strncmp(passWord, "sha256$", 7) != 0) {
          char hp[97];
          if (hashPassword(p, hp, sizeof(hp))) updateOrCreateJson("/users.json", pathP, hp);
        }
        generateToken(token, sizeof(token));
        sessionAdd(token, userIdx == 0 ? ROLE_ADMIN : ROLE_USER);
        JsonDocument resDoc;
        resDoc["token"] = token;
        resDoc["role"] = u;
        if (userIdx == 0 && strcmp(p, DEF_ADMIN) == 0) resDoc["mustChange"] = true;   // الواجهة تفرض شاشة الإعداد الأول
        String res; serializeJson(resDoc, res);
        loginFails = 0; loginLockUntil = 0;
        logPrintf("Login ok: %s\n", u);
        request->send(200, "application/json", res);
        return;
      }
    }
    logPrintf("Login failed: %s\n", u);
    if (++loginFails >= 5) { loginFails = 0; loginLockUntil = millis() + 30000; if (!loginLockUntil) loginLockUntil = 1; }
    request->send(401);
  });

  server.on("/logout", HTTP_POST, [](AsyncWebServerRequest *request) {
    request->send(sessionOk(request, ROLE_ADMIN | ROLE_USER, true) ? 200 : 401);
  });

  server.on("/login/reset_status", HTTP_GET, [](AsyncWebServerRequest *request){
    JsonDocument d;
    if (resetDone && (millis() - resetDoneAt) < 60000) { d["state"] = "done"; d["admin"] = "admin123"; d["user"] = "user123"; }
    else if (resetWaitUntil) { int32_t left = (int32_t)(resetWaitUntil - millis()); d["state"] = "waiting"; d["left"] = left > 0 ? left / 1000 : 0; d["pin"] = resetPin; }
    else d["state"] = "idle";
    String o; serializeJson(d, o);
    request->send(200, "application/json", o);
  });
}
