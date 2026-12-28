# MSO-19.2 protocol reference

The following describes the tested model 6/revision 0, USB ID `3195:f190`. It does not establish compatibility with other MSO-19 revisions. See the [public C API](../lib/mso19.h) and [library implementation](../lib/mso19.c) for exact operation and error handling.

## USB serial and framing

Linux exposes the instrument through the cp210x driver (typically `/dev/ttyUSB0`), configured at **460800 baud, 8N1, no flow control**.

Register requests use the prefix `40 4C 44 53 7E`, one or more encoded 16-bit register/data words (high byte first), and terminator `7E`. Writes do not return an acknowledgement. The register encoding is implemented in `mso19_encode_register()`.

| Request | Bytes | Response |
|---|---|---|
| Status (register 2) | `40 4C 44 53 7E 42 40 7E` | One byte |
| Buffer (register 1) | `40 4C 44 53 7E 41 40 7E` | 3072 bytes |

Both requests use a zero data value. Status bit 6 set is treated as a protocol error. The low status nibble denotes the acquisition state:

| Low nibble | State |
|---|---|
| 1 | Idle (e.g. 0x21, 0x31) |
| 3, 4 | Armed / waiting for trigger; state 3 not independently verified |
| 5 | Triggered, record filling |
| 6 | Data ready |

Persistent acquisition requires the low five bits to equal 0x16 for a ready record (e.g. 0x36).

## Sample format and calibration

Each buffer contains 1024 simultaneous samples, three bytes per sample. Bit 6 is a required data marker in every byte; bit 7 is ignored. For bytes `b0`, `b1`, `b2`:

```c
analog_raw = (b0 & 0x3f) | ((b1 & 0x0f) << 6);
digital = ((b1 >> 4) & 3) | ((b2 & 0x3f) << 2);
```

Analog data is 10-bit (0–1023), inverted relative to input voltage; digital bits 0–7 correspond to D0–D7.

The 19-digit USB serial string encodes, in order:

| Field | Decimal digits |
|---|---:|
| ADC volts-per-bit coefficient (`vbit_raw`) | 5 |
| Factory DAC offset | 3 |
| Raw offset range | 3 |
| Model | 1 |
| Revision | 1 |
| Instrument serial number | 6 |

The GUI converts codes to probe-tip volts using `(512 - analog_raw) * (vbit_raw / 10000000.0) * probe_factor`. For the tested instrument, raw coefficient 42963 gives approximately 4.2963 mV/count at 1× and a centered display span of about ±2.2 V. This is an acquisition range, not a maximum safe input rating.

With factory DAC code 344, REF captures had mean approximately 511.32 counts. A measured 1.686 V AA cell gave average codes 120.568 and 903.551 in opposite polarities, yielding a slope magnitude of 4.3066 mV/count (within approximately 0.24% of the factory coefficient). No persistent calibration fields are written. Raw DAC overrides are experimental, not a calibrated offset control.

## Acquisition registers (bank 0)

| Register | Purpose |
|---|---|
| 1–2 | Sample-buffer and status requests |
| 3–4 | Trigger word, low byte then high byte |
| 5–6 | Digital pattern and ignore mask (1 = don't care) |
| 7–8 | Raw trigger position, low then high (live range 3–1020) |
| 9–10 | Clock word, high then low |
| 11 | Initial pulse-width value 4, not user-adjustable |
| 12–13 | DAC command, high then low |
| 14 | ADC/controller reset, DAC load, arm and force; bit 7 set = DC, clear = AC |
| 15 | Bank selection; bit 5 enables experimental slow mode |

Analog trigger word: raw threshold 0–1023, with 0x0400 set for falling edge. Digital trigger word: 0xE000 with 0x0400 set for rising match; registers 5/6 hold the pattern and ignore mask. Exact digital transition semantics beyond the observed D0 cases need testing.

Initialization selects bank 0, resets ADC (`R14=0x50,0x10`), checks idle, configures clock and factory offset, loads the DAC (`R14=0x30`), and selects the vendor's logic threshold command 0x8FFF (3.3 V family). Persistent acquisition allows settling time before arming. Alternate logic thresholds, output modes and calibration writes are not implemented.

Arm uses `R14=0x91,0x92,0x90`; force uses `0x98,0x90`. AC selection clears bit 7 on R14 writes. Auto may force after 50 ms if no trigger is observed and the record is not already filling; Normal/Single never force. Individual serial operations retain timeouts. Triggered record fill is bounded; slow clocks receive an additional two-buffer fill allowance.

Live clock or trigger changes require verified idle. Clock transitions between fast and slow include R15 while the bank stays zero. Stop/reconfiguration cancels acquisition with `R14=0x91,0x90` and verifies idle before returning ECANCELED. Other acquisition errors invalidate the prepared session; close/reopen before reusing the device.

A recognized non-idle post-reset state may settle for approximately 500 ms. If a valid ready buffer is present on initial status or after reset, read and validate one old 3072-byte buffer and discard it. If ready remains asserted, reset the controller and require verified idle. Malformed data, persistent non-idle or unexpected states fail; no stale samples are published as a new capture.

## Sample-clock table

Effective sample rates apply to the tested MSO-19.2, not other hardware revisions. Slow mode uses R15 = 0x20.

| Mode | S/s | Clock word | Evidence |
|---|---:|---|---|
| Fast | 1000000 | 0x0362 | Visually checked |
| Fast | 500000 | 0x03C6 | Measured ~499497 S/s |
| Fast | 250000 | 0x078E | Visually checked |
| Fast | 200000 | 0x07F2 | Provisional |
| Fast | 100000 | 0x0FE6 | Visually checked |
| Fast | 50000 | 0x1FCE | Provisional |
| Fast | 25000 | 0x3F9E | Provisional |
| Fast | 20000 | 0x4F86 | Provisional |
| Fast | 10000 | 0x9F0E | Provisional |
| Slow | 5000 | 0x03C6 | Provisional |
| Slow | 2500 | 0x078E | Provisional |
| Slow | 1000 | 0x0FE6 | Provisional |
| Slow | 500 | 0x1FCE | Provisional |
| Slow | 250 | 0x3F9E | Provisional |
| Slow | 100 | 0x9F0E | Provisional |

At 0x03C6, a 1002 Hz reference square wave (Fluke 179) measured 498–499 samples per period: 1002 × 498.5 ≈ 499497 S/s. The vendor reference labels 0x03C6 as 1 MS/s; the tested board differs by a factor of two. The slow table adopts that factor provisionally; neither its divisor nor rates have been independently measured. A slower 50 S/s setting is not enabled.

## Library use

Include [mso19.h](../lib/mso19.h) and link `libmso19.a`. Discover/identify the device, initialize `mso19_device` with `.fd = -1`, open the verified port, then prepare and acquire using the persistent API. Use `mso19_triggered_capture()` for a never-force wait; `mso19_auto_capture()` permits Auto forcing. Only change settings between captures while verified idle. Always close the device when done. The caller owns serial access and must not call these operations concurrently on the same device.

## References

- [Sigrok MSO-19 protocol description](https://www.sigrok.org/wiki/Link_Instruments_MSO-19)
- [Historical driver discussion](https://sourceforge.net/p/sigrok/mailman/sigrok-devel/?limit=250&page=18)
- [Vendor PiMSO19 documentation](https://www.linkinstruments.com/wiki/index.php/PiMSO19)
- [PiMSO19 reference implementation](https://github.com/tkrmnz/mso19fcgi)

The instrument library is independently implemented from protocol facts and bench measurements.
