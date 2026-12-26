# MQTT و Home Assistant

من تبويب **MQTT** أدخل عنوان الوسيط (Broker) والمستخدم وكلمة المرور ثم فعّله. إن كان **الظهور تلقائيًا** مفعّلًا، يظهر الجهاز في Home Assistant بلا أي ضبط (تكامل MQTT مع البادئة الافتراضية `homeassistant`).

## ما يظهر

| المصدر | الكيان في Home Assistant |
|---|---|
| الجهاز | حرارة المعالج، قوة الواي فاي، الذاكرة الحرة، مدة التشغيل (كل 30 ثانية)، وزر إعادة تشغيل |
| `p:switch` | `switch` |
| `p:slider` | `number` |
| `p:button` | `button` |
| `p:input` | `text` |
| `p:label` و`p:progress` | `sensor` |
| `mqtt.sensor` | `sensor` بوحدة وصنف |

- لا يحتاج السكريبت أي تعديل: أدوات لوحته تظهر وحدها، والتحكم بها يستدعي دوالها كأنك ضغطتها في الواجهة.
- قيم `p:emit` (الصفحات المخصصة) لا تظهر تلقائيًا، استعمل `mqtt.sensor`. تطبيقات الحساسات في المتجر (`weather_station` `sht_monitor` `aht_dash` `bme_monitor` `light_meter` `power_meter` `tilt_level`) تفعل ذلك وتحدّث قيمها كل 5 ثوانٍ.
- `mqtt.set(id, nil)` يجعل القيمة «غير معروفة» (مثلًا عند فشل القراءة).
- عند إيقاف السكريبت تصير كياناته «غير متاحة»، وعند حذفه من المختبر تُحذف (إن كان MQTT متصلًا وقتها).
- القيم تُفحص كل ثانية وتُرسل عند التغير فقط.

## من Lua

```lua
mqtt.sensor("lux", {name = "Light", unit = "lx", class = "illuminance"})   -- 12 حساسًا إجمالًا
timer.every(5000, function() mqtt.set("lux", adc.read_mv(0) / 10) end)

mqtt.publish("home/hall/motion", true)            -- topic, value [, retain] ؛ تعيد true أو false
mqtt.subscribe("home/+/cmd", function(data, topic) log(topic, data) end)   -- 8 اشتراكات إجمالًا
mqtt.unsubscribe("home/+/cmd")
if mqtt.connected() then log("ok") end
```

- `~/x` اختصار لـ `esp32c3/<id>/x` الخاص بهذا الجهاز.
- الحدود: الموضوع 63 حرفًا والقيمة 127 بايت. `data` تصل **نصًا** دائمًا (استعمل `tonumber`).
- المنشور قبل اكتمال الاتصال ينتظر في طابور من 8 رسائل، ويُرسل المتبقي قبل `sys.deep_sleep`.
- قبل النوم العميق لا يعلن الجهاز أنه غير متصل، فتبقى آخر قراءة ظاهرة.

## المواضيع

| الموضوع | المحتوى |
|---|---|
| `esp32c3/<id>/status` | `online` / `offline` |
| `esp32c3/<id>/state` | JSON بحالة الجهاز |
| `esp32c3/<id>/ui/<script>/<widget>/state` | قيمة الأداة |
| `esp32c3/<id>/ui/<script>/<widget>/set` | أمر |
| `esp32c3/<id>/cmd/restart` | `PRESS` |

اللوحة الثانية للسكريبت نفسه يصير اسمها `<script>_p2`.

## الأمان

- الاتصال **غير مشفّر** (لا TLS): استعمله داخل الشبكة المحلية، ولا تصله بوسيط على الإنترنت.
- كل من يملك حق النشر على الوسيط يستطيع التحكم. ألغِ **السماح بالتحكم** لتبقى القراءة فقط.
- الأوامر المحفوظة (retained) تُتجاهل عند الاتصال، كي لا يعيد أمر قديم تشغيل الجهاز.
- كلمة المرور لا تُعرض في الواجهة، لكنها محفوظة نصًا على الجهاز وفي ملف النسخة الاحتياطية.
