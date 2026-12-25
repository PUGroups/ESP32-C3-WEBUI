-- يتطلب درايفر ina219. عدّل أرجل I2C هنا:
local SDA, SCL = 8, 9
i2c.begin(SDA, SCL, 100000)
local p = ui.panel("INA219")
p:page("ui/power_meter.html")
local dev
local function ensure()
  if dev then return dev end
  local d, err = drv.open("ina219", {shunt_mohm = 100})
  if not d then p:emit("err", tostring(err)) return nil end
  dev = d
  return dev
end
local mwh, last = 0, nil
p:on("reset", function() mwh = 0 end)
-- Home Assistant (إن كان MQTT مفعّلًا): آخر القيم كل 5 ثوانٍ؛ nil = قراءة فاشلة تظهر «غير معروفة»
local last = {}
if mqtt then
  mqtt.sensor("v", {name = "Voltage", unit = "V", class = "voltage"})
  mqtt.sensor("i", {name = "Current", unit = "mA", class = "current"})
  mqtt.sensor("w", {name = "Power", unit = "W", class = "power"})
  mqtt.sensor("e", {name = "Energy", unit = "Wh", class = "energy"})
  timer.every(5000, function()
    for _, id in ipairs({"v", "i", "w", "e"}) do mqtt.set(id, last[id]) end
  end)
end
timer.every(1000, function()
  local s = ensure()
  if not s then return end
  local v, i, w = s:read()
  if not v then last = {} p:emit("err", tostring(i)) return end
  p:emit("err", "")
  mwh = mwh + w / 3600
  last = {v = v / 1000, i = i, w = w / 1000, e = mwh / 1000}
  p:emit("d", {v / 1000, i, w, mwh})
end)
function on_stop() if dev then dev:close() end end
