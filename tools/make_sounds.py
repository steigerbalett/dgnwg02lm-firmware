#!/usr/bin/env python3
"""app/sounds/*.wav -> app/src/recorded.h. Aufruf aus dem Repo: python3 tools/make_sounds.py

Die Aufnahmen (11025 Hz, mono, 16 Bit) kommen als IMA ADPCM in die Firmware, das sind 4 Bit je Wert statt 16. Woher sie
stammen, steht in THIRD_PARTY.md."""
import os
import wave
R = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
OUT = os.path.join(R, "app/src/recorded.h")
RATE = 11025
SOUNDS = ("dog", "rooster")
STEPS = [7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157,
         173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707,
         1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635,
         13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767]


def samples(name):
    with wave.open(os.path.join(R, "app/sounds", name + ".wav"), "rb") as w:
        if (w.getnchannels(), w.getsampwidth(), w.getframerate()) != (1, 2, RATE):
            raise SystemExit(f"{name}.wav muss mono sein, mit 16 Bit und {RATE} Hz")
        b = w.readframes(w.getnframes())
    x = [int.from_bytes(b[i:i + 2], "little", signed=True) for i in range(0, len(b), 2)]
    return x[:len(x) // 2 * 2]


def step(value, index, code):
    """was record_next() in audio.c mit einem Wert macht"""
    s = STEPS[index]
    d = (s >> 3) + (s if code & 4 else 0) + (s >> 1 if code & 2 else 0) + (s >> 2 if code & 1 else 0)
    value = max(-32768, min(32767, value - d if code & 8 else value + d))
    return value, max(0, min(88, index + (((code & 3) + 1) * 2 if code & 4 else -1)))


def pack(x):
    value = index = 0
    codes = []
    for want in x:
        code = min(range(16), key=lambda c: abs(step(value, index, c)[0] - want))
        value, index = step(value, index, code)
        codes.append(code)
    return bytes(a | b << 4 for a, b in zip(codes[::2], codes[1::2]))


def rows(numbers, per_line):
    v = [str(n) for n in numbers]
    return "".join("\t" + ", ".join(v[i:i + per_line]) + ",\n" for i in range(0, len(v), per_line))


def header():
    s = "/* erzeugt von tools/make_sounds.py aus app/sounds/, nicht von Hand aendern */\n"
    s += "static const uint16_t adpcm_steps[%d] = {\n%s};\n" % (len(STEPS), rows(STEPS, 12))
    for name in SOUNDS:
        d = pack(samples(name))
        s += "static const uint8_t rec_%s[%d] = {\n%s};\n" % (name, len(d), rows(d, 24))
    return s


def current():
    with open(OUT, encoding="utf-8") as f:
        return f.read() == header()


if __name__ == "__main__":
    with open(OUT, "w", encoding="utf-8", newline="\n") as f:
        f.write(header())
    print("app/src/recorded.h:", ", ".join(f"{n} {len(samples(n)) // 2} Bytes" for n in SOUNDS))
