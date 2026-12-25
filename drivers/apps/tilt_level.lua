-- يتطلب درايفر mpu6050. عدّل أرجل I2C هنا:
local SDA, SCL = 8, 9
i2c.begin(SDA, SCL, 100000)
local p = ui.panel("MPU6050")
p:page("ui/tilt_level.html")
local dev
local function ensure()
  if dev then return dev end
  local d, err = drv.open("mpu6050", {})
  if not d then p:emit("err", tostring(err)) return nil end
  dev = d
  return dev
end
-- Home Assistant (إن كان MQTT مفعّلًا): آخر القيم كل 5 ثوانٍ؛ nil = قراءة فاشلة تظهر «غير معروفة»
local last = {}
if mqtt then
  mqtt.sensor("pitch", {name = "Pitch", unit = "°"})
  mqtt.sensor("roll", {name = "Roll", unit = "°"})
  timer.every(5000, function()
    for _, id in ipairs({"pitch", "roll"}) do mqtt.set(id, last[id]) end
  end)
end
timer.every(100, function()
  local s = ensure()
  if not s then return end
  local ax, ay, az = s:read()
  if not ax then last = {} p:emit("err", tostring(ay)) return end
  last.pitch = math.floor(math.deg(math.atan(-ax, math.sqrt(ay * ay + az * az))) * 10 + 0.5) / 10
  last.roll = math.floor(math.deg(math.atan(ay, az)) * 10 + 0.5) / 10
  p:emit("a", {ax, ay, az})
end)
function on_stop() if dev then dev:close() end end
