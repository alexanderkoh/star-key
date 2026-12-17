# Testing on a real console

Nothing here has run on real hardware yet. The values below come from mGBA and SameBoy, which agree. If you try it on a Game Boy Color, or on a handheld that behaves like one, a report is very welcome: open an issue.

## What you need

- **A flash cartridge for Game Boy and Game Boy Color** with the MBC5 mapper, at least 1 MiB (8 Mbit) of ROM and 8 KiB of SRAM, ideally with a battery. A Game Boy Advance cartridge will not do.
- **Without SRAM or a battery** everything still works. The payment counter stays at 1 or starts again after power-off, and the account is forgotten.
- **A color console.** In a monochrome mode the ROM shows `COLOR CONSOLE ONLY` and stops.

Check the file before flashing:

```bash
shasum -a 256 site/star-key.gbc
```

It must match the hash at the bottom of the web page (`site/index.html`).

## Steps

Every screen is in [expected_screens.png](hardware/expected_screens.png). B goes back everywhere.

1. **Power on.** The splash plays for 3 s, then the title. Press START and make a character, or press B to skip.
2. **Tools, Hardware info.** It measures for 2 s. Expect `CPU CGB`, `Normal` near 16459 and `Double` near 32917, both `Pass` (within 1%). Hold each button and watch it appear.
3. **Tools, Crypto tests.** Start a stopwatch as you press A. Expect `Public key Pass`, `Signature Pass`, `Keygen 6.3 s`, `Sign 7.5 s`, and about 14 s on the stopwatch.
4. **Its QR.** Press A. Scan the code with a phone and check the text on a computer:

   ```bash
   node tools/verify/verify.mjs --qr 'PASTE-THE-TEXT-HERE'
   ```

   Expect `VERIFY PASSED`.
5. **Tools, SHA-2 tests.** Expect two passes, `SHA-512 1180 ms` and `SHA-256 3273 ms`.
6. **Receive.** Any QR reader should show `GDLVVGABQKYQVN6VJP7NHSLEA45A5YLS6PNKMIZFV4BBU2HXA5IRVHUR`. **Never send money to it:** the key is public.
7. **Send.** Type `alice`, press the `.my` key, then START. Type `20.5` and press START. The review reads `alice.my`, `Your own contact`, `20.5 XLM`. Press A. About 9 s later the QR appears with `V6-L x3` under it. Scan it and check it as in step 4.
8. **A longer name.** Send again to a name of 9 characters or more in all. Its QR reads `V7-L x2`: smaller squares, the hardest code to scan.

## What to report

- The console or handheld and its firmware, and the cartridge (mapper, ROM and SRAM size).
- The first 8 characters of the SHA-256 you flashed.
- Photos of steps 2, 3 and 5, and of any screen that differs from the sheet.
- Stopwatch times for steps 3 and 7.
- For each QR, whether it scanned and how readily, with the verifier's output.
- Anything odd: freezes, garbled tiles, wrong colours.

## If something goes wrong

- **A crypto test fails.** This is the most useful thing to report. Photograph it, run step 2, and send both.
- **Hardware info does not pass,** or the stopwatch is far off: the timer or the speed switch behaves differently from the emulators. Send the numbers.
- **The QR will not scan.** Raise the brightness, hold the phone steady 10 to 20 cm away, and turn off any display filter.
