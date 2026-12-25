-- يتطلب درايفر bme280. عدّل أرجل I2C هنا:
local SDA, SCL = 8, 9
i2c.begin(SDA, SCL, 100000)
local p = ui.panel("BME280")
p:page("ui/bme_monitor.html")
local dev
local function ensure()
  if dev then return dev end
  local d, err = drv.open("bme280", {})
  if not d then p:emit("err", tostring(err)) return nil end
  dev = d
  return dev
end
-- Home Assistant (إن كان MQTT مفعّلًا): آخر القيم كل 5 ثوانٍ؛ nil = قراءة فاشلة تظهر «غير معروفة»
local last = {}
if mqtt then
  mqtt.sensor("t", {name = "Temperature", unit = "°C", class = "temperature"})
  mqtt.sensor("p", {name = "Pressure", unit = "hPa", class = "atmospheric_pressure"})
  mqtt.sensor("h", {name = "Humidity", unit = "%", class = "humidity"})
  timer.every(5000, function()
    for _, id in ipairs({"t", "p", "h"}) do mqtt.set(id, last[id]) end
  end)
end
timer.every(3000, function()
  local s = ensure()
  if not s then return end
  local t, pr, h = s:read()
  if not t then last = {} p:emit("err", tostring(pr)) return end
  last = {t = t / 100, p = pr / 100, h = h / 100}
  p:emit("t", t / 100)
  p:emit("p", pr / 100)
  p:emit("h", h / 100)
end)
function on_stop() if dev then dev:close() end end
