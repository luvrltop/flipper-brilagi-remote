# Brilagi Remote

A Flipper Zero app that controls a Brilagi (Falcon II) ceiling lamp over Bluetooth LE, using only the Flipper's built-in radio.

- Lamp on and off
- Brightness up and down
- Warmer and colder light
- One-shot timer that turns the lamp on or off at a set time

Developed with a Brilagi Falcon II LED lamp and Momentum firmware. Other lamps that use the LampSmart Pro protocol may also work, but they are untested.

## Controls

**Remote page**

| Button | Action |
|---|---|
| OK | On |
| Hold OK | Off |
| Up / Down | Brighter / dimmer |
| Left / Right | Warmer / colder |
| Back | Open the timer page |
| Hold Back | Exit |

**Timer page**

| Button | Action |
|---|---|
| Up / Down | Choose a row |
| Left / Right | Change the value |
| OK | Send the chosen ON or OFF signal now, as a test |
| Back | Return to the remote page |

The timer only works while the app is open, and it fires once. The app uses the Flipper's own clock, so check that it is right.

## Build

You need [ufbt](https://pypi.org/project/ufbt/) and the ID of your own remote.

1. Create a file called `my_remote.h` next to `application.fam`:

   ```c
   #pragma once
   #define MY_REMOTE_ID 0x12345678u // replace with your remote's ID
   ```

2. Connect the Flipper, close qFlipper and run:

   ```
   ufbt launch
   ```

If the Flipper reports an API mismatch on Momentum firmware, run this first:

```
ufbt update --index-url=https://up.momentum-fw.dev/firmware/directory.json
```


## Finding your remote's ID

1. Hold the remote next to your phone and scan with the nRF Connect app while pressing a button.
2. Look for a very strong signal with a list of 13 services that starts with `08F0, 8010`. It may be shown as "TemperatureSensor".
3. Paste the 13 values into this script:

   ```python
   services = "08F0 8010 ..."  # all 13 values, separated by spaces

   XBOX = bytes.fromhex(
       "B7FD9326363FF7CC34A5E5F171D83115"
       "04C723C31896059A071280E2EB27B275"
   )
   b = b"".join(int(s, 16).to_bytes(2, "little") for s in services.split())[2:]
   assert len(b) == 24, "13 values needed"
   seed = b[20]
   plain = [XBOX[(seed + i + 9) & 31] ^ seed ^ b[2 + i] for i in range(18)]
   print(f"0x{int.from_bytes(bytes(plain[4:8]), 'little'):08X}")
   ```

## How it works

The remote never connects to the lamp. Each button press is broadcast as a few Bluetooth LE advertisements, with the command hidden inside a fake list of services.

I worked it out in these steps:

1. **Find the band.** An nRF24 channel scan on the Flipper showed activity near 2402, 2426 and 2480 MHz when I pressed buttons. Those are the three Bluetooth LE advertising channels.
2. **Capture packets.** nRF Connect showed the raw data. The remote sends the same press in two formats, LampSmart Pro and Zhi Mei.
3. **Decode them.** The packet prefixes matched protocols already documented by the [ha-ble-adv](https://github.com/NicoIIT/ha-ble-adv) project. The checksums matched too, which confirmed the decoding.
4. **Rebuild them in C.** The packet builder was checked byte for byte against the captures.

A LampSmart packet carries a counter, the remote's ID and a command. These are scrambled with XOR and followed by a CRC-16. The counter goes up on every press, so the lamp can tell a new press from a repeat.

`protocol.c` can build both formats. The app sends LampSmart by default, which is set by `app->protocol` in `brilagi_remote.c`.

## Credits

- Protocol details come from [ha-ble-adv](https://github.com/NicoIIT/ha-ble-adv) by @NicoIIT. `protocol.c` is a C port of parts of it, used under the MIT License below.
- Packet decoding and much of the code were done with the help of Claude.

This is an unofficial project and is not affiliated with Brilagi.

<details>
<summary>ha-ble-adv license (MIT)</summary>

MIT License

Copyright (c) 2019 - 2025  @NicoIIT

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.

</details>
