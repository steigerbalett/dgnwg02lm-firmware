# Structure, building and tests

[Deutsch](README.md) | **English**

The code of the firmware is in `../app`. Here is everything that connects it with the Marvell SDK from [amazon-freertos](https://github.com/aws/amazon-freertos). Its licence allows passing on a finished `.bin` together with a suitable licence text.

| Part | Version |
|---|---|
| Marvell SDK | WMSDK mw320 from amazon-freertos, "Marvell Use License Agreement for public github" |
| FreeRTOS | FreeRTOS-Kernel V10.4.3-LTS-Patch-3, the FPU is used |
| Network | lwIP 2.2.1 with the security fixes in `patches` |
| Firmware of the Wi-Fi chip | 14.88.36.p135, is packed inside the `.bin` and exactly fits the driver next to it |
| Size | 568 KB, initial version 397 KB, there is room for 1024 KB each |

## When a new firmware does not run

If it does not get into the Wi-Fi, the previous one starts again after 10 minutes at the latest. **Leave the power on** and then open `http://<IP of the gateway>/log`: it shows what the new firmware reported last, without name and password of the Wi-Fi.

If it does not start at all, it counts this itself and changes to the other bank after the fourth attempt (`src/early.c`). This takes a few seconds, or about three minutes if it hangs instead of crashing. It also works when neither ring nor button do. For this there has to be a complete firmware in the other bank.

If there is still no sign of life: hold the button while plugging in until the ring turns green, then release it. This starts the other bank. Over SWD `tools/swd_diagnose.py` shows the state and the same output.

## Building (Linux or WSL)

```sh
sudo apt install gcc-arm-none-eabi libnewlib-arm-none-eabi make python3 git
python3 tools/holen.py
make -j4
make -j4 INITIAL=1
```

`holen.py` puts the four foreign projects next to this repo, exactly in the version from `fremd.json`. If they are somewhere else, use `holen.py <folder>` and `make FREMD=<folder>`.

Result: `out/dgw/dgw.bin` and `out/dgw-initial/dgw-initial.bin`, each with `LIZENZ.txt`. With GCC 13.2 from Ubuntu 24.04 the result is always the same byte for byte: the date in it is that of the last commit that changed `app` or `mw320`.

Releasing a new version: raise `VERSION` in the `Makefile`, write a section each in `CHANGELOG.md` and `CHANGELOG.en.md`, push.

## Passing it on

- Always the `.bin` **together with its `LIZENZ.txt`**. It contains the terms for the parts by Marvell and the licence texts of all other parts.
- Never pass on the libraries and the Wi-Fi firmware by Marvell on their own, only as part of the finished firmware.
- Do not disassemble the closed libraries (`vendors/marvell/WMSDK/mw320/bin/libs`) or take them apart, the licence forbids it.
- With `heap_marvell.c` the SDK also contains a file under the GPL. It is not used here, `src/heap.c` replaces it.

This is our reading of the licences, not legal advice.

## Tests

`tests/emu.py` imitates chip, flash, boot loader, sound, Zigbee chip and the network, the finished ARM code runs inside it. Only the Wi-Fi part by Marvell is replaced by `tests/fake_wlan.c`.

```sh
make -j4 EMU=1 && make -j4 EMU=1 INITIAL=1
sudo tests/alle.sh                                  # everything, about 10 minutes. Or one by one:
sudo python3 tests/test_firmware.py out einrichten       # first
sudo python3 tests/test_firmware.py out ha               # also wecker, github, zigbee, zigbee_ha, update, rueckfall, wlan, initial, gross, gross_b, dauer
sudo python3 tests/test_diagnose.py out
sudo python3 tests/test_early.py out                # breaks the start in 11 places
```

- You need root for a network card `tap` and the Python packages from `../tests/requirements.txt`.
- On a slow or busy computer the clock of the imitated device runs slower. The tests then take longer, the result is the same.
- With different `DGW_NR=0` to `9` several parts run at the same time.
- `DGW_PRIO=f0` calculates with 4 instead of 3 bits for the priority of the interrupts. The chip has 3, data sheet and SDK say 4.
- `tests/test_wlanfw.c` unpacks the Wi-Fi firmware with the code of the SDK and compares it with the original.
- `tests/test_diagnose.py <dgw.axf> "<version>"` prints the entry for `tools/swd_diagnose.py`. It only applies to exactly this build.

## Structure

| File | Purpose |
|---|---|
| `src/start.c` | start of FreeRTOS, crash, settings (PSM), place of the Wi-Fi firmware |
| `src/early.c` | fallback to the other bank when the firmware does not even start |
| `src/wlan.c` | home network and setup Wi-Fi over the library `libwlcmgr.a` |
| `src/netz.c`, `inc/lwipopts.h` | connection between the Wi-Fi driver and lwIP |
| `src/dhcpd.c` | DHCP for the setup Wi-Fi |
| `src/heap.c` | free memory |
| `src/log.c` | last output, survives a restart |
| `src/wlanfw.S`, `tools/wlanfw.py` | Wi-Fi firmware in the `.bin` |
| `tools/mkbin.py` | turns the ELF into the `.bin` for the boot loader |
| `fremd.json`, `tools/holen.py`, `tools/neues.py` | foreign projects: versions, fetching, looking for new ones and for vulnerabilities |
| `tools/paket.py` | puts together the files of a release |
| `tools/lizenz.py`, `LIZENZ-BIN.txt` | licence text that belongs to every `.bin` |
