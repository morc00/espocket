-- ESP-NOW bot dashboard for 128x64 radios (RadioMaster Pocket)
-- Put it in /SCRIPTS/TELEMETRY, then: Model > Display > Screen 1 > Script > espbot

local modelId = "?"
local modelName = ""

local function init()
  modelName = model.getInfo().name or ""
  for i = 0, 1 do
    local module = model.getModule(i)
    if module and module.Type == 5 then -- CRSF / ExpressLRS
      modelId = module.modelId
      break
    end
  end
end

local function number(name)
  local v = getValue(name)
  return type(v) == "number" and v or 0
end

-- Horizontal bar with the zero in the middle
local function stickBar(x, y, label, source)
  local w = 48
  local mid = x + 8 + w / 2
  lcd.drawText(x, y, label, SMLSIZE)
  lcd.drawRectangle(x + 8, y, w + 1, 6)
  local len = math.floor(number(source) * (w / 2 - 2) / 1024 + 0.5)
  len = math.max(-(w / 2 - 2), math.min(w / 2 - 2, len))
  if len > 0 then
    lcd.drawFilledRectangle(mid, y + 1, len + 1, 4, FORCE)
  elseif len < 0 then
    lcd.drawFilledRectangle(mid + len, y + 1, 1 - len, 4, FORCE)
  else
    lcd.drawLine(mid, y + 1, mid, y + 4, SOLID, FORCE)
  end
end

-- Switch shown as a knob at the bottom, middle or top
local function switchBox(x, y, label, source)
  local v = number(source)
  local pos = v > 341 and 0 or (v < -341 and 2 or 1)
  lcd.drawRectangle(x, y, 9, 19)
  lcd.drawFilledRectangle(x + 2, y + 2 + pos * 5, 5, 5, FORCE)
  lcd.drawText(x + 2, y + 21, label, SMLSIZE)
end

local function run(event)
  lcd.clear()

  -- getRSSI() is 0 without a link, also when the sensors were never discovered
  local linked = getRSSI() > 0

  lcd.drawText(2, 1, modelName)
  lcd.drawText(127, 1, "RX " .. modelId, RIGHT)
  lcd.drawFilledRectangle(0, 0, 128, 9, 0)

  if linked then
    lcd.drawText(1, 12, number("RQly") .. "%", MIDSIZE)
    local rssi = number("1RSS")
    if rssi ~= 0 then
      lcd.drawText(46, 11, rssi .. "dB", SMLSIZE)
    end
    local volts = number("RxBt")
    if volts > 0 then
      lcd.drawText(127, 12, string.format("%.1fV", volts), MIDSIZE + RIGHT)
    end
    local status = getValue("FM")
    if type(status) == "string" then
      lcd.drawText(1, 26, status)
    end
  else
    lcd.drawText(1, 12, "NO LINK", MIDSIZE + BLINK)
    lcd.drawText(1, 26, "Open the RF Link tool", SMLSIZE)
  end

  for i = 1, 4 do
    stickBar(1, 36 + (i - 1) * 7, i, "ch" .. i)
  end
  for i = 5, 8 do
    switchBox(66 + (i - 5) * 16, 35, i, "ch" .. i)
  end
  return 0
end

return { init = init, run = run }
