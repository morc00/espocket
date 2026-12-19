-- TNS|RF Link|TNE
-- Choose External, internal ELRS or internal ESP-NOW, only one at a time.
-- For 128x64 radios (RadioMaster Pocket) with the ELRS + ESP-NOW firmware v3.
local VERSION = "v3"
local COL2 = 70
local MAXLINES = 6
local LINKS = { "External", "Int ELRS", "Int ESP-NOW" }
local EXT, ELRS, ESPNOW = 1, 2, 3
local CHARS = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 _-.,:;!?@#$%&*+=/()[]{}<>|~^'\"`\\"
local RESULTS = { "Disarm first", "Receiver connected", "Restart radio first", "Saving failed", "Not possible now" }

local page = "main"     -- main, espnow, confirm, phrase
local line, offset = 1, 0
local edit = nil        -- value being edited
local state = nil       -- last answer of the module
local stateTime = 0
local askTime = 0
local phrase = nil
local ask = nil         -- link to confirm
local want = nil        -- link we are switching to
local wantTime, wantSent = 0, 0
local message, messageTime = nil, 0
local text, charIdx = "", 1
local elrs = nil        -- the ExpressLRS script while it is open

local function say(msg)
  message = msg
  messageTime = getTime()
end

local function send(cmd, ...)
  local frame = { 0xEE, 0xEA, 0xE5, string.byte(cmd) }
  for _, v in ipairs({ ... }) do
    frame[#frame + 1] = v
  end
  return crossfireTelemetryPush(0x2D, frame)
end

local function readString(data, pos)
  local s = ""
  while data[pos] and data[pos] ~= 0 do
    s = s .. string.char(data[pos])
    pos = pos + 1
  end
  return s
end

local function receive()
  repeat
    local cmd, d = crossfireTelemetryPop()
    if cmd == 0x2B and d[2] == 0xEE and d[3] == 0xE5 then
      if d[4] == 83 then -- S
        local f = d[5]
        local old = state
        state = {
          espnow = bit32.btest(f, 1), linked = bit32.btest(f, 2), armed = bit32.btest(f, 4),
          wrongId = bit32.btest(f, 8), wifiError = bit32.btest(f, 16), leaving = bit32.btest(f, 32),
          receiver = bit32.btest(f, 64), model = bit32.btest(f, 128),
          rx = d[7], botId = d[8], id = d[9], ch = d[10], rate = d[11], power = d[12],
          otherId = d[13], lq = d[14], phraseLen = d[15], name = readString(d, 17)
        }
        stateTime = getTime()
        if d[6] ~= 0 then
          say(RESULTS[d[6]] or "Error")
          want = nil
        end
        if old and (old.rx ~= state.rx or old.phraseLen ~= state.phraseLen) then
          phrase = nil
        end
      elseif d[4] == 80 then -- P
        phrase = readString(d, 5)
      end
    end
  until cmd == nil
end

local function moduleType(i)
  local m = model.getModule(i)
  return m and m.Type or 0
end

local function online()
  return state and getTime() - stateTime < 200
end

local function currentLink()
  if moduleType(0) == 5 then
    if not online() then return nil end
    return state.espnow and ESPNOW or ELRS
  end
  return moduleType(1) ~= 0 and EXT or nil
end

-- EdgeTX resets the channel range when the type changes, so put it back afterwards
local function setType(i, newType)
  local old = model.getModule(i)
  if old.Type == newType then return end
  model.setModule(i, { Type = newType })
  if newType ~= 0 then
    model.setModule(i, { modelId = old.modelId })
  end
end

local function switchTo(link)
  want = link
  wantTime = getTime()
  wantSent = 0
  if link == EXT then
    setType(0, 0)
    if moduleType(1) == 0 then setType(1, 5) end
    want = nil
    say("External module on")
  else
    setType(1, 0)
    setType(0, 5)
  end
end

local function poll()
  local now = getTime()
  receive()
  if moduleType(0) ~= 5 then
    return
  end
  if want and online() and not state.leaving then
    if state.espnow == (want == ESPNOW) then
      say(LINKS[want] .. " on")
      want = nil
    elseif now - wantSent > 150 then
      wantSent = now
      send("M", want == ESPNOW and 1 or 0)
    end
  end
  if want and now - wantTime > 1200 then
    want = nil
    say("No answer from module")
  end
  if now - askTime >= 40 then
    askTime = now
    if online() and state.espnow and phrase == nil then
      send("P")
      phrase = false -- asked, do not ask for it all the time
    else
      if phrase == false then phrase = nil end
      send("S")
    end
  end
end

local function statusText()
  if want then return "Switching.." end
  if moduleType(0) ~= 5 then
    return moduleType(1) ~= 0 and "External" or "All off"
  end
  if not online() then return "No module" end
  if state.leaving then return "Restart" end
  if not state.espnow then return state.receiver and "Connected" or "Searching" end
  if state.wifiError then return "WiFi err" end
  if not state.model then return "No model" end
  if state.linked then return "Linked" end
  if state.wrongId then return "Bot ID " .. state.otherId end
  return "Searching"
end

local function open(newPage)
  page = newPage
  line, offset, edit = 1, 0, nil
end

local function phraseText()
  if not phrase then return "..." end
  return phrase == "" and "As ELRS" or string.sub(phrase, 1, 9)
end

-- Rows: { name, value text, kind, min, max, current value, function(value) -> text, save function }
local function rows()
  if page == "main" then
    local cur = want or currentLink() or 0
    local r = {
      { "RF Link", LINKS[cur] or "---", "value", 1, 3, cur, function(v) return LINKS[v] or "---" end,
        function(v)
          if v ~= currentLink() or (moduleType(0) ~= 0 and moduleType(1) ~= 0) then
            ask, page = v, "confirm"
          end
        end, 54 },
      { "Status", statusText(), nil, col = 54 },
      { "> ExpressLRS", nil, "elrs" },
      { "> ESP-NOW", nil, "espnow" },
      { "----EXIT (" .. VERSION .. ")----", nil, "exit" },
    }
    return r
  end
  local on = online() and state.espnow
  local s = on and state or { rx = 0, botId = 255, id = 0, ch = 6, rate = 1, power = 2, name = "" }
  local kind = on and "value" or nil
  local function field(n) return function(v) send("F", n, v) end end
  return {
    { "Status", on and statusText() or "Off" },
    { "Bot", s.name ~= "" and string.sub(s.name, 1, 9) or "-" },
    { "Bot ID", nil, kind, -1, 63, s.botId > 63 and -1 or s.botId,
      function(v) return v < 0 and "Auto (" .. s.rx .. ")" or tostring(v) end,
      function(v) send("F", 0, v < 0 and 255 or v) end },
    { "Phrase", on and phraseText() or "---", on and phrase and "phrase" },
    { "WiFi Ch", nil, kind, 1, 11, s.ch, tostring, field(1) },
    { "Send Rate", nil, kind, 0, 2, s.rate, function(v) return ({ "25", "50", "100" })[v + 1] .. "Hz" end, field(2) },
    { "Power", nil, kind, 0, 2, s.power, function(v) return ({ "Low", "Medium", "High" })[v + 1] end, field(3) },
    { "----BACK----", nil, "back" },
  }
end

local function title(name)
  lcd.drawFilledRectangle(0, 0, LCD_W, 9, FORCE)
  lcd.drawText(1, 1, message or name, INVERS)
  local linked = online() and (state.linked or state.receiver)
  lcd.drawText(120, 1, linked and "C" or "-", INVERS)
end

local function moveLine(list, step)
  local n = #list
  line = line + step
  if line < 1 then line = n elseif line > n then line = 1 end
  if line <= offset then offset = line - 1 end
  if line > offset + MAXLINES then offset = line - MAXLINES end
end

local function runElrs()
  for _, name in ipairs({ "elrs", "elrsV3" }) do
    local chunk = loadScript("/SCRIPTS/TOOLS/" .. name .. ".lua")
    if chunk then
      elrs = chunk()
      if elrs.init then elrs.init() end
      return
    end
  end
  say("elrs.lua not found")
end

local function runList(event)
  local list = rows()
  if line > #list then line = #list end
  local row = list[line]
  if edit then
    if event == EVT_VIRTUAL_NEXT then
      edit = math.min(edit + 1, row[5])
    elseif event == EVT_VIRTUAL_PREV then
      edit = math.max(edit - 1, row[4])
    elseif event == EVT_VIRTUAL_EXIT or row[3] ~= "value" then
      edit = nil
    elseif event == EVT_VIRTUAL_ENTER then
      local v = edit
      edit = nil
      row[8](v)
      if page == "confirm" then return 0 end
    end
  elseif event == EVT_VIRTUAL_NEXT then
    moveLine(list, 1)
  elseif event == EVT_VIRTUAL_PREV then
    moveLine(list, -1)
  elseif event == EVT_VIRTUAL_EXIT then
    if page == "main" then return 1 end
    open("main")
  elseif event == EVT_VIRTUAL_ENTER then
    local kind = row[3]
    if kind == "value" and not want then
      edit = math.max(row[6], row[4])
    elseif kind == "espnow" then
      open("espnow")
    elseif kind == "elrs" then
      if online() and state.espnow and moduleType(0) == 5 then
        say("ESP-NOW is on")
      else
        runElrs()
        return 0
      end
    elseif kind == "phrase" then
      text, charIdx, page = phrase, 1, "phrase"
      return 0
    elseif kind == "back" then
      open("main")
    elseif kind == "exit" then
      return 1
    end
  end

  list = rows()
  title(page == "main" and "RF Link" or "ESP-NOW")
  for i = 1, MAXLINES do
    local r = list[i + offset]
    if r then
      local y = 1 + i * 9
      local sel = i + offset == line
      local value = r[2]
      if r[7] and (value == nil or (sel and edit)) then
        value = r[7]((sel and edit) or r[6])
      end
      lcd.drawText(1, y, r[1], (sel and value == nil) and INVERS or 0)
      if value then
        lcd.drawText(r[9] or r.col or COL2, y, value, sel and (INVERS + (edit and BLINK or 0)) or 0)
      end
    end
  end
  return 0
end

local function runConfirm(event)
  if event == EVT_VIRTUAL_EXIT then
    open("main")
  elseif event == EVT_VIRTUAL_ENTER then
    local link = ask
    open("main")
    if online() and state.armed then
      say(RESULTS[1])
    elseif getRSSI() > 0 and not (online() and state.espnow) then
      say(RESULTS[2])
    else
      switchTo(link)
    end
    return 0
  end
  title("Change RF link?")
  lcd.drawText(1, 12, "To: " .. (LINKS[ask] or ""))
  lcd.drawText(1, 24, "Present link stops!")
  lcd.drawText(1, 34, "Aircraft must be OFF")
  lcd.drawText(1, 52, "ENTER = yes  RTN = no")
  return 0
end

local function runPhrase(event)
  if event == EVT_VIRTUAL_NEXT then
    charIdx = (charIdx + 1) % (#CHARS + 1) -- 0 is SAVE
  elseif event == EVT_VIRTUAL_PREV then
    charIdx = (charIdx - 1) % (#CHARS + 1)
  elseif event == EVT_VIRTUAL_ENTER and charIdx == 0 then
    send("W", string.byte(text, 1, -1))
    phrase = nil
    askTime = getTime()
    page = "espnow"
    return 0
  elseif event == EVT_VIRTUAL_ENTER then
    if #text < 32 then text = text .. string.sub(CHARS, charIdx, charIdx) end
  elseif event == EVT_VIRTUAL_EXIT then
    if #text == 0 then
      page = "espnow"
      return 0
    end
    text = string.sub(text, 1, -2)
  end
  title("Phrase  " .. #text .. "/32")
  local x, y = 1, 12
  lcd.drawText(x, y, string.sub(text, 1, 16))
  if #text >= 16 then
    y = 21
    lcd.drawText(x, y, string.sub(text, 17))
  end
  if charIdx == 0 then
    lcd.drawText(86, 53, "[SAVE]", INVERS)
  elseif #text < 32 then
    local pos = (#text == 0 or #text == 16) and 1 or lcd.getLastPos()
    local c = string.sub(CHARS, charIdx, charIdx)
    lcd.drawText(pos + 1, y, c == " " and "_" or c, INVERS)
  end
  if #text == 0 then
    lcd.drawText(1, 21, "Empty = as ELRS")
  end
  lcd.drawText(1, 34, "Wheel: pick character")
  lcd.drawText(1, 43, "ENTER: add  RTN: del")
  if charIdx ~= 0 then lcd.drawText(86, 53, "[SAVE]") end
  lcd.drawText(1, 53, "Left of a:")
  return 0
end

local function run(event, touchState)
  if event == nil then return 2 end
  if elrs then
    if elrs.run(event, touchState) ~= 0 then
      elrs = nil
      collectgarbage("collect")
      open("main")
    end
    return 0
  end
  poll()
  if message and getTime() - messageTime > 250 then message = nil end
  lcd.clear()
  if page == "confirm" then return runConfirm(event) end
  if page == "phrase" then return runPhrase(event) end
  return runList(event)
end

return { run = run }
