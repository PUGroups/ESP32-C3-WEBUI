-- يتطلب درايفر bh1750. عدّل أرجل I2C هنا:
local SDA, SCL = 8, 9
i2c.begin(SDA, SCL, 100000)
local p = ui.panel("BH1750")
p:page("ui/light_meter.html")
local dev
local function ensure()
  if dev then return dev end
  local d, err = drv.open("bh1750", {})
  if not d then p:emit("err", tostring(err)) return nil end
  dev = d
  return dev
end
-- Home Assistant (إن كان MQTT مفعّلًا): آخر القيم كل 5 ثوانٍ؛ nil = قراءة فاشلة تظهر «غير معروفة»
local last = {}
if mqtt then
  mqtt.sensor("l", {name = "Light", unit = "lx", class = "illuminance"})
  timer.every(5000, function()
    for _, id in ipairs({"l"}) do mqtt.set(id, last[id]) end
  end)
end
timer.every(500, function()
  local s = ensure()
  if not s then return end
  local lx = s:read()
  if not lx then last = {} p:emit("err", "read") return end
  last.l = lx / 10
  p:emit("lux", lx / 10)
end)
function on_stop() if dev then dev:close() end end
