-- psgplay.lua: MAME's ColecoVision runs the SDK's screen kernel, and this
-- script is the cart behind it for the sound alone. It plays a record of
-- the sound mailbox that the plugin wrote on the Mac (PSGT_PSG: main.c's
-- PSGT_CAPTURE file) by MAME's own clock, so the kernel sends the PSG
-- exactly what the cart would, when the cart would. No lists are served:
-- the screen stays black. test/loudness.sh runs it, headless.
--
-- A record: 4 bytes of time (microseconds from the plugin's start, little
-- end first), a kind (0: the 10 SND bytes follow; 1: the noise control
-- byte follows), then its bytes.

if psgplay_loaded then return end       -- MAME runs it again at each reset
psgplay_loaded = true

local f = assert(io.open(assert(os.getenv("PSGT_PSG"), "PSGT_PSG"), "rb"))
local data = f:read("a")
f:close()
local recs, p = {}, 1
while p + 5 <= #data do
  local t, kind = string.unpack("<I4B", data, p)
  local n = kind == 0 and 10 or 1
  recs[#recs + 1] = { t = t, kind = kind, bytes = data:sub(p + 5, p + 4 + n) }
  p = p + 5 + n
end
assert(#recs > 0, "no records in PSGT_PSG")
print(string.format("psgplay: %d records, %.1f s", #recs, recs[#recs].t / 1e6))

local mb = {}
for i = 0, 0x7F do mb[i] = 0 end
local silence = { 0x80, 0x00, 0x9F, 0xA0, 0x00, 0xBF, 0xC0, 0x00, 0xDF, 0xFF }
for i = 1, 10 do mb[i] = silence[i] end

local prog = manager.machine.devices[":maincpu"].spaces["program"]
local t0, at, done = nil, 1, false

local function catch_up()
  local now = manager.machine.time:as_double()
  if not t0 then t0 = now end
  local us = (now - t0) * 1e6
  while at <= #recs and recs[at].t <= us do
    local r = recs[at]
    if r.kind == 0 then
      for i = 1, 10 do mb[i] = r.bytes:byte(i) end
    else
      mb[0x0C] = r.bytes:byte(1)          -- NCTL, then NSEQ
      mb[0x0B] = (mb[0x0B] + 1) & 0xFF
    end
    mb[0] = (mb[0] + 1) & 0xFF            -- SND_SEQ last
    at = at + 1
  end
  if at > #recs and not done and us > recs[#recs].t + 500000 then
    done = true
    print(string.format("psgplay: all %d records played", #recs))
    manager.machine:exit()
  end
end

-- the kernel's mailbox, from its sound routine (LD A,(SND_SEQ) / LD HL,$7002 /
-- CP (HL) / RET Z): $8F00 now, all in the kernel's own 8K; $FF00 in older
-- kernels. Its reports are the 128 bytes after it.
local MB
for a = 0x8000, 0x8400 do
  if prog:read_u8(a) == 0x3A and prog:read_u8(a + 3) == 0x21 and prog:read_u8(a + 4) == 0x02 and
     prog:read_u8(a + 5) == 0x70 and prog:read_u8(a + 6) == 0xBE and prog:read_u8(a + 7) == 0xC8 then
    MB = prog:read_u8(a + 1) | prog:read_u8(a + 2) << 8
    break
  end
end
MB = MB or 0xFF00

psgplay_tap = prog:install_read_tap(MB, MB + 0xFF, "cart", function(offset, d, mask)
  if offset >= MB + 0x80 then
    return 0xFF                           -- the kernel's reports
  end
  if offset == MB then catch_up() end
  return mb[offset - MB]                  -- (LIST_SEQ never changes: no list is read)
end)
