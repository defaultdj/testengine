#!/usr/bin/env python3
# =============================================================================
#  tools/gen_sound_pack.py — сборка звукового пака «в духе Source»
# =============================================================================
#  Зачем: чужие сэмплы (в том числе из Half-Life 2) брать в проект нельзя.
#  Но приём можно: у Valve звуки лежат папками по смыслу — physics/,
#  ambient/, buttons/, npc/. Мы делаем ТАК ЖЕ, только синтезом.
#
#  Скрипт пишет .wav (22050 Гц, 16 бит, моно) в папку пака. Папка целиком
#  подхватывается игрой: src/t_audio.c ищет assets/audio/<pак>/ и грузит
#  всё, что похоже на имя звука.
#
#  Использование:
#      python3 tools/gen_sound_pack.py                 # пак по умолчанию
#      python3 tools/gen_sound_pack.py --out DIR       # в другую папку
#
#  Всё, что здесь есть — математика. Ни одного скачанного файла.
# =============================================================================
import argparse
import math
import os
import struct
import wave

RATE = 22050


# --- утилиты -----------------------------------------------------------------
class Buf:
    """Буфер сэмплов -1..1."""

    def __init__(self):
        self.s = []

    def add(self, v):
        self.s.append(max(-1.0, min(1.0, v)))

    def write(self, path, gain=1.0):
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with wave.open(path, "wb") as w:
            w.setnchannels(1)
            w.setsampwidth(2)
            w.setframerate(RATE)
            frames = b"".join(
                struct.pack("<h", int(max(-1.0, min(1.0, x * gain)) * 32000))
                for x in self.s
            )
            w.writeframes(frames)
        return len(self.s)


class Rng:
    """Свой генератор: воспроизводимо от запуска к запуску."""

    def __init__(self, seed=12345):
        self.v = seed

    def noise(self):
        self.v = (self.v * 1664525 + 1013904223) & 0xFFFFFFFF
        return ((self.v >> 8) & 0xFFFF) / 32768.0 - 1.0

    def uni(self, a=0.0, b=1.0):
        return a + (self.noise() * 0.5 + 0.5) * (b - a)


def env_exp(t, k):
    return math.exp(-k * t)


def lowpass(x, c):
    return x * c + (1.0 - c) * 0.0  # заглушка не нужна, фильтры ниже


# --- «physics/»: удары, скрежет, падения -------------------------------------
def gen_thud(dur=0.24, f0=90.0, drop=0.55, noise=0.3, seed=1):
    """Глухой удар: низкий тон с падением частоты + короткий шум."""
    r = Rng(seed)
    b = Buf()
    n = int(RATE * dur)
    for i in range(n):
        t = i / n
        tt = i / RATE
        e = (1.0 - t) ** 2
        f = f0 * (1.0 - drop * t)
        s = math.sin(2 * math.pi * f * tt) * e
        s += r.noise() * e * noise
        b.add(s * 0.9)
    return b


def gen_wood_hit(dur=0.18, seed=2):
    """Дерево: щелчок + быстро гаснущий резонанс."""
    r = Rng(seed)
    b = Buf()
    n = int(RATE * dur)
    lp = 0.0
    for i in range(n):
        t = i / n
        tt = i / RATE
        e = math.exp(-9.0 * t)
        lp += (r.noise() - lp) * 0.45
        s = lp * e * 0.7
        s += math.sin(2 * math.pi * 320 * tt) * math.exp(-16.0 * t) * 0.25
        b.add(s)
    return b


def gen_metal_scrape(dur=0.7, seed=3):
    """Скрежет металла: узкополосный шум с блуждающей частотой."""
    r = Rng(seed)
    b = Buf()
    n = int(RATE * dur)
    y1 = y2 = 0.0
    for i in range(n):
        t = i / n
        e = math.sin(math.pi * t)
        c = 0.80 + 0.12 * math.sin(2 * math.pi * 2.5 * t)
        y1 = y1 * c + r.noise() * (1 - c)
        y2 = y2 * c + y1 * (1 - c)
        b.add(y2 * e * 2.2)
    return b


def gen_glass(dur=0.5, seed=4):
    """Стекло: набор высоких «звонов» с разным затуханием."""
    r = Rng(seed)
    b = Buf()
    n = int(RATE * dur)
    freqs = [2100, 2870, 3610, 4460]
    for i in range(n):
        tt = i / RATE
        s = 0.0
        for k, f in enumerate(freqs):
            s += math.sin(2 * math.pi * f * tt + k) * math.exp(-(6 + 3 * k) * tt) * 0.12
        s += r.noise() * math.exp(-25.0 * tt) * 0.25
        b.add(s)
    return b


# --- «ambient/»: фон, ветер, гул ---------------------------------------------
def gen_groan(dur=2.2, f0=61.0, seed=5):
    """Низкий скрипящий гул: две близкие частоты дают биения."""
    b = Buf()
    n = int(RATE * dur)
    for i in range(n):
        t = i / n
        tt = i / RATE
        e = math.sin(math.pi * t) if t < 0.15 else (1.0 - 0.35 * t)
        s = math.sin(2 * math.pi * f0 * tt) * 0.22
        s += math.sin(2 * math.pi * (f0 * 1.013) * tt) * 0.18
        s += math.sin(2 * math.pi * (f0 * 2.02) * tt) * 0.05
        s *= e
        b.add(s)
    return b


def gen_wind(dur=3.0, seed=6):
    """Ветер: шум через медленно меняющийся фильтр, с порывами."""
    r = Rng(seed)
    b = Buf()
    n = int(RATE * dur)
    lp = 0.0
    for i in range(n):
        t = i / n
        gust = 0.55 + 0.45 * math.sin(2 * math.pi * 0.7 * t)
        c = 0.02 + 0.05 * gust
        lp += (r.noise() - lp) * c
        edge = min(1.0, t * 6) * min(1.0, (1 - t) * 6)
        b.add(lp * 3.4 * gust * edge)
    return b


def gen_heartbeat(dur=1.1, seed=7):
    """Сердце: два удара, второй тише — универсальный приём напряжения."""
    def beat(b, start, amp):
        n = int(RATE * 0.16)
        for i in range(n):
            tt = i / RATE
            e = math.exp(-14.0 * tt)
            b.s.append(0) if False else None
            s = math.sin(2 * math.pi * (58 * (1 - 0.4 * tt)) * tt) * e * amp
            idx = start + i
            if idx < len(b.s):
                b.s[idx] += s
            else:
                b.s.append(s)

    b = Buf()
    b.s = [0.0] * int(RATE * dur)
    beat(b, 0, 0.9)
    beat(b, int(RATE * 0.30), 0.6)
    return b


# --- «buttons/»: интерфейс и техника ---------------------------------
def gen_click(dur=0.06, seed=8):
    r = Rng(seed)
    b = Buf()
    n = int(RATE * dur)
    for i in range(n):
        t = i / n
        e = math.exp(-30.0 * t)
        b.add(r.noise() * e * 0.8)
    return b


def gen_beep(freq=880.0, dur=0.12, seed=9):
    b = Buf()
    n = int(RATE * dur)
    for i in range(n):
        t = i / n
        e = min(1.0, t * 20) * min(1.0, (1 - t) * 20)
        b.add(math.sin(2 * math.pi * freq * (i / RATE)) * e * 0.35)
    return b


def gen_hum_loop(freq=50.0, dur=3.0, seed=10):
    """Петля гула: края сведены к нулю, чтобы не щёлкала."""
    b = Buf()
    n = int(RATE * dur)
    for i in range(n):
        tt = i / RATE
        s = math.sin(2 * math.pi * freq * tt) * 0.20
        s += math.sin(2 * math.pi * (freq * 1.014) * tt) * 0.16
        s += math.sin(2 * math.pi * (freq * 2.01) * tt) * 0.04
        edge = min(1.0, tt / 0.15) * min(1.0, (dur - tt) / 0.15)
        b.add(s * edge)
    return b


# --- «npc/»: дыхание и голоса без слов -------------------------------------
def gen_breath(dur=0.9, seed=11):
    r = Rng(seed)
    b = Buf()
    n = int(RATE * dur)
    lp = 0.0
    for i in range(n):
        t = i / n
        if t < 0.45:
            e = math.sin(math.pi * t / 0.45)
        elif t > 0.55:
            e = math.sin(math.pi * (t - 0.55) / 0.45) * 0.8
        else:
            e = 0.0
        lp += (r.noise() - lp) * (0.10 + 0.06 * math.sin(2 * math.pi * 2 * t))
        b.add(lp * e * 1.6)
    return b


def gen_voice_low(dur=0.8, f0=110.0, seed=12):
    """Голос без слов: тон с вибрато и двумя формантами."""
    r = Rng(seed)
    b = Buf()
    n = int(RATE * dur)
    ph = 0.0
    for i in range(n):
        t = i / n
        tt = i / RATE
        vib = 1.0 + 0.02 * math.sin(2 * math.pi * 5.5 * tt)
        ph += 2 * math.pi * f0 * vib / RATE
        e = min(1.0, t * 8) * (1.0 - t) ** 1.5
        s = math.sin(ph) * 0.35
        s += math.sin(ph * 2) * 0.18
        s += math.sin(ph * 3) * 0.08
        s += r.noise() * 0.02          # придыхание
        b.add(s * e)
    return b


def gen_scream(dur=1.0, f0=260.0, seed=13):
    """Крик: тон с «дрожью» и шумом — для тревоги, но не для реплик."""
    r = Rng(seed)
    b = Buf()
    n = int(RATE * dur)
    ph = 0.0
    for i in range(n):
        t = i / n
        vib = 1.0 + 0.10 * math.sin(2 * math.pi * 7.5 * (i / RATE))
        ph += 2 * math.pi * f0 * (1.0 - 0.25 * t) * vib / RATE
        e = min(1.0, t * 6) * (1.0 - t) ** 1.2
        s = math.sin(ph) * 0.30 + math.sin(ph * 1.5) * 0.12
        s += r.noise() * 0.12
        b.add(s * e)
    return b


# --- «ui/»: события игры ---------------------------------------------------
def gen_pickup(seed=14):
    b = Buf()
    n = int(RATE * 0.14)
    for i in range(n):
        t = i / n
        e = (t / 0.04) if t < 0.04 else (1 - (t - 0.04) / 0.96)
        f = 620.0 if t < 0.5 else 930.0
        s = math.sin(2 * math.pi * f * (i / RATE)) * e * 0.30
        s += math.sin(2 * math.pi * f * 2 * (i / RATE)) * e * 0.08
        b.add(s)
    return b


def gen_coin(seed=15):
    b = Buf()
    n = int(RATE * 0.30)
    for i in range(n):
        tt = i / RATE
        e = math.exp(-9.0 * (i / n))
        s = math.sin(2 * math.pi * 1780 * tt) * 0.30
        s += math.sin(2 * math.pi * 2410 * tt) * 0.20
        s += math.sin(2 * math.pi * 3120 * tt) * 0.12
        s *= (0.75 + 0.25 * math.sin(2 * math.pi * 38 * tt)) * e
        b.add(s)
    return b


def gen_deny(seed=16):
    b = Buf()
    n = int(RATE * 0.16)
    for i in range(n):
        t = i / n
        tt = i / RATE
        e = math.exp(-7.0 * t)
        b.add(math.sin(2 * math.pi * (190 - 40 * t) * tt) * e * 0.4)
    return b


def gen_step(tone=1.0, seed=17):
    r = Rng(seed)
    b = Buf()
    n = int(RATE * 0.09)
    lp = 0.0
    for i in range(n):
        t = i / n
        tt = i / RATE
        e = (1 - t) ** 2
        lp += (r.noise() - lp) * 0.35
        s = lp * e * 0.55
        s += math.sin(2 * math.pi * 70 * tone * tt) * e * 0.18
        b.add(s)
    return b


def gen_land(seed=18):
    b = Buf()
    n = int(RATE * 0.22)
    r = Rng(seed)
    for i in range(n):
        t = i / n
        tt = i / RATE
        e = (1 - t) ** 2
        s = math.sin(2 * math.pi * (55 - 18 * t) * tt) * 0.8
        s += r.noise() * 0.25
        b.add(s * e * 0.7)
    return b


def gen_hurt(seed=19):
    b = Buf()
    n = int(RATE * 0.25)
    r = Rng(seed)
    for i in range(n):
        t = i / n
        tt = i / RATE
        e = math.exp(-6.0 * t)
        s = math.sin(2 * math.pi * (150 - 90 * t) * tt) * e * 0.55
        s += r.noise() * e * 0.25
        b.add(s)
    return b


def gen_craft(seed=20):
    b = Buf()
    n = int(RATE * 0.35)
    for i in range(n):
        t = i / n
        tt = i / RATE
        e = math.exp(-3.0 * t)
        step = 0 if t < 0.33 else (1 if t < 0.66 else 2)
        f = 392.0 * (1.26 ** step)
        s = math.sin(2 * math.pi * f * tt) * e * 0.28
        s += math.sin(2 * math.pi * f * 1.5 * tt) * e * 0.10
        b.add(s)
    return b


def gen_door(dur=0.9, seed=21):
    """Дверь: долгий скрип с рывками."""
    r = Rng(seed)
    b = Buf()
    n = int(RATE * dur)
    y1 = y2 = 0.0
    for i in range(n):
        t = i / n
        # ступенчатый скрип: медленно, потом срыв
        c = 0.86 + 0.09 * math.sin(2 * math.pi * 1.3 * t) + 0.04 * (1 if (int(t * 9) % 2) == 0 else -1)
        y1 = y1 * c + r.noise() * (1 - c)
        y2 = y2 * c + y1 * (1 - c)
        e = math.sin(math.pi * t) * (0.7 + 0.3 * math.sin(2 * math.pi * 1.7 * t))
        b.add(y2 * e * 2.0)
    return b


# --- каталог пака -------------------------------------------------------------
#  Имена папок и файлов повторяют логику Source — так «знакомо» на уровне
#  структуры, но содержимое наше.
PACK = {
    "physics": {
        "thud_heavy": lambda: gen_thud(0.26, 78, 0.5, 0.35, 101),
        "thud_soft": lambda: gen_thud(0.18, 120, 0.6, 0.2, 102),
        "wood_hit": lambda: gen_wood_hit(0.18, 103),
        "wood_break": lambda: gen_wood_hit(0.34, 104),
        "metal_scrape": lambda: gen_metal_scrape(0.7, 105),
        "metal_hit": lambda: gen_thud(0.30, 210, 0.3, 0.55, 106),
        "glass_break": lambda: gen_glass(0.5, 107),
        "body_fall": lambda: gen_thud(0.40, 62, 0.45, 0.45, 108),
    },
    "ambient": {
        "groan_low": lambda: gen_groan(2.2, 61, 201),
        "groan_deep": lambda: gen_groan(3.0, 43, 202),
        "wind_loop": lambda: gen_wind(3.0, 203),
        "hum_room": lambda: gen_hum_loop(50, 3.0, 204),
        "heartbeat": lambda: gen_heartbeat(1.1, 205),
    },
    "buttons": {
        "click": lambda: gen_click(0.06, 301),
        "switch_heavy": lambda: gen_wood_hit(0.12, 302),
        "beep_ok": lambda: gen_beep(880, 0.12, 303),
        "beep_err": lambda: gen_beep(220, 0.18, 304),
        "terminal_hum": lambda: gen_hum_loop(120, 2.0, 305),
    },
    "npc": {
        "breath_slow": lambda: gen_breath(0.9, 401),
        "breath_heavy": lambda: gen_breath(1.3, 402),
        "voice_low": lambda: gen_voice_low(0.8, 110, 403),
        "voice_deep": lambda: gen_voice_low(1.0, 86, 404),
        "scream_far": lambda: gen_scream(1.0, 260, 405),
    },
    "ui": {
        "pickup": lambda: gen_pickup(501),
        "coin": lambda: gen_coin(502),
        "deny": lambda: gen_deny(503),
        "craft": lambda: gen_craft(504),
        # Шагов камня здесь НЕТ сознательно: их звук — личный, игрок кладёт
        # свои файлы в assets/audio/custom/steps/ (см. README там). Наши
        # step_stone_* смешивались с ними в одном наборе, и «только мои»
        # было не получить. Нет своих — играет синтез в t_audio.c.
        "land": lambda: gen_land(508),
        "hurt": lambda: gen_hurt(509),
        "door_creak": lambda: gen_door(0.9, 510),
    },
}


def main():
    ap = argparse.ArgumentParser(description="Собрать пак звуков (синтез, без чужих файлов)")
    ap.add_argument("--out", default="assets/audio/synth", help="куда писать .wav")
    ap.add_argument("--gain", type=float, default=1.0, help="общая громкость")
    args = ap.parse_args()

    total = 0
    bytes_total = 0
    by_cat = {}

    for cat, sounds in PACK.items():
        for name, fn in sounds.items():
            buf = fn()
            path = os.path.join(args.out, cat, name + ".wav")
            frames = buf.write(path, args.gain)
            total += 1
            by_cat[cat] = by_cat.get(cat, 0) + 1
            bytes_total += frames * 2

    print("пак собран:", args.out)
    for cat in PACK:
        print("  %-9s %d звуков" % (cat + "/", by_cat.get(cat, 0)))
    print("  всего %d файлов, %.1f КБ" % (total, bytes_total / 1024.0))


if __name__ == "__main__":
    main()
