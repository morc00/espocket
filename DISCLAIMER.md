# Disclaimer

**Read this before flashing or using anything from this repository.**

- **Experimental.** This is hobby software and has had very little testing on real hardware.
  It may contain bugs that cause loss of control.
- **Not for flying.** The ESP-NOW link is meant for ground robots and bench projects. Do not use it
  to control aircraft, or anything that can hurt people or damage property if control is lost.
- **This also changes your ExpressLRS module firmware.** Official ExpressLRS is the safer choice for
  aircraft. If you use ExpressLRS from this build, first test link, failsafe, arming and range on the
  ground with propellers removed.
- **Remove propellers and lift wheels off the ground** for every first test.
- **Not secure.** ESP-NOW packets are signed to keep your gear and other people's gear apart. They
  are not encrypted, and this is not a security feature to rely on.
- **Radio rules are your responsibility.** Check that the frequencies, power and equipment you use
  are legal where you are.
- **Flashing can fail** and may leave the RF module needing recovery. Flashing unofficial firmware
  may affect your warranty.

**No warranty.** The software is provided "as is", without warranty of any kind, to the extent
permitted by law. The authors and contributors are not liable for any injury, damage, loss or legal
consequence from its use. See sections 15 and 16 of the [GNU GPL v3](LICENSE). You use it at your own
risk.

**Not affiliated.** This is an unofficial project. It is not made, endorsed or supported by
ExpressLRS, EdgeTX, RadioMaster or Espressif. Their names belong to their owners and are used only to
say what this works with. Please do not ask those projects for help with this firmware.
