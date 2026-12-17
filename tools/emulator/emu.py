"""Headless Game Boy Color emulation for tests.

Loads the mGBA libretro core in-process through ctypes: no window, no audio
device, nothing on the desktop. Sound can be kept in memory (record_audio)
and written to a WAV file; nothing is played. One Emu per process (a libretro core is a
singleton).

    emu = Emu("build/star-key.gbc")
    emu.run(60)
    emu.press("A")
    emu.frame().save("shot.png")

Emulated time is counted in frames: one GBC frame is 70224 dot clocks,
59.7275 frames per emulated second, in normal and double speed alike.
Wall-clock time of this process says nothing about console speed.
"""

from __future__ import annotations

import ctypes as C
import os
from pathlib import Path

# libretro joypad ids
KEYS = {"B": 0, "SELECT": 2, "START": 3, "UP": 4, "DOWN": 5, "LEFT": 6, "RIGHT": 7, "A": 8}
FPS = 4194304 / 70224  # 59.7275 frames per emulated second

_ENV_SET_PIXEL_FORMAT = 10
_ENV_GET_SYSTEM_DIRECTORY = 9
_ENV_GET_VARIABLE = 15
_ENV_GET_SAVE_DIRECTORY = 31
_ENV_SET_MEMORY_MAPS = 36 | 0x10000
_MEMORY_SAVE_RAM = 0
_MEMORY_SYSTEM_RAM = 2

DEFAULT_CORE = Path(__file__).resolve().parent / "cores" / "mgba_libretro.dylib"

# Core options. Force the CGB model so the result does not depend on the
# core's auto-detection.
_OPTIONS = {b"mgba_gb_model": b"Game Boy Color", b"mgba_use_bios": b"OFF", b"mgba_skip_bios": b"ON"}


class _GameInfo(C.Structure):
    _fields_ = [("path", C.c_char_p), ("data", C.c_void_p), ("size", C.c_size_t), ("meta", C.c_char_p)]


class _Variable(C.Structure):
    _fields_ = [("key", C.c_char_p), ("value", C.c_char_p)]


class _MemDesc(C.Structure):
    _fields_ = [
        ("flags", C.c_uint64),
        ("ptr", C.c_void_p),
        ("offset", C.c_size_t),
        ("start", C.c_size_t),
        ("select", C.c_size_t),
        ("disconnect", C.c_size_t),
        ("len", C.c_size_t),
        ("addrspace", C.c_char_p),
    ]


class _MemMap(C.Structure):
    _fields_ = [("descriptors", C.POINTER(_MemDesc)), ("num", C.c_uint)]


_ENV_CB = C.CFUNCTYPE(C.c_bool, C.c_uint, C.c_void_p)
_VIDEO_CB = C.CFUNCTYPE(None, C.c_void_p, C.c_uint, C.c_uint, C.c_size_t)
_AUDIO_CB = C.CFUNCTYPE(None, C.c_int16, C.c_int16)
_AUDIO_BATCH_CB = C.CFUNCTYPE(C.c_size_t, C.c_void_p, C.c_size_t)
_POLL_CB = C.CFUNCTYPE(None)
_STATE_CB = C.CFUNCTYPE(C.c_int16, C.c_uint, C.c_uint, C.c_uint, C.c_uint)


class Emu:
    def __init__(self, rom: str | os.PathLike, core: str | os.PathLike | None = None):
        core_path = Path(core or os.environ.get("GBC_LIBRETRO_CORE") or DEFAULT_CORE)
        if not core_path.exists():
            raise FileNotFoundError(f"libretro core not found at {core_path}; run tools/emulator/fetch_core.sh")
        self._lib = C.CDLL(str(core_path))
        self._rom = Path(rom).read_bytes()
        self._rom_buf = C.create_string_buffer(self._rom, len(self._rom))
        self._keys: set[int] = set()
        self._pixel_format = 0
        self._frame: tuple[bytes, int, int, int] | None = None
        self._dir = C.create_string_buffer(b"/tmp")
        self._optvals = {k: C.create_string_buffer(v) for k, v in _OPTIONS.items()}
        self.frames = 0
        self.record_audio = False
        self.audio = bytearray()   # int16 stereo, interleaved, while record_audio

        self._cbs = (
            _ENV_CB(self._environment),
            _VIDEO_CB(self._video),
            _AUDIO_CB(lambda l, r: None),
            _AUDIO_BATCH_CB(self._audio_batch),
            _POLL_CB(lambda: None),
            _STATE_CB(self._input_state),
        )
        lib = self._lib
        lib.retro_get_memory_data.restype = C.c_void_p
        lib.retro_get_memory_data.argtypes = [C.c_uint]
        lib.retro_get_memory_size.restype = C.c_size_t
        lib.retro_get_memory_size.argtypes = [C.c_uint]
        lib.retro_load_game.restype = C.c_bool
        lib.retro_load_game.argtypes = [C.POINTER(_GameInfo)]
        lib.retro_set_environment(self._cbs[0])
        lib.retro_set_video_refresh(self._cbs[1])
        lib.retro_set_audio_sample(self._cbs[2])
        lib.retro_set_audio_sample_batch(self._cbs[3])
        lib.retro_set_input_poll(self._cbs[4])
        lib.retro_set_input_state(self._cbs[5])
        lib.retro_init()
        info = _GameInfo(str(rom).encode(), C.cast(self._rom_buf, C.c_void_p), len(self._rom), None)
        if not lib.retro_load_game(C.byref(info)):
            raise RuntimeError(f"core refused {rom}")

    # -- libretro callbacks -------------------------------------------------

    def _environment(self, cmd: int, data) -> bool:
        if cmd == _ENV_SET_PIXEL_FORMAT:
            self._pixel_format = C.cast(data, C.POINTER(C.c_int))[0]
            return True
        if cmd in (_ENV_GET_SYSTEM_DIRECTORY, _ENV_GET_SAVE_DIRECTORY):
            C.cast(data, C.POINTER(C.c_char_p))[0] = C.cast(self._dir, C.c_char_p)
            return True
        if cmd == _ENV_GET_VARIABLE:
            var = C.cast(data, C.POINTER(_Variable))[0]
            buf = self._optvals.get(var.key)
            if buf is None:
                return False
            C.cast(data, C.POINTER(_Variable))[0].value = C.cast(buf, C.c_char_p)
            return True
        if cmd == _ENV_SET_MEMORY_MAPS:
            return True
        return False

    def _video(self, data, width, height, pitch):
        if data:
            self._frame = (C.string_at(data, pitch * height), width, height, pitch)

    def _audio_batch(self, data, frames):
        if self.record_audio and data:
            self.audio += C.string_at(data, frames * 4)
        return frames

    def _input_state(self, port, device, index, key_id) -> int:
        return 1 if port == 0 and key_id in self._keys else 0

    # -- driving ------------------------------------------------------------

    def run(self, frames: int = 1, keys=()):
        """Advance `frames` frames with `keys` held."""
        self._keys = {KEYS[k] for k in keys}
        for _ in range(frames):
            self._lib.retro_run()
        self.frames += frames
        self._keys = set()

    def press(self, key: str, hold: int = 4, after: int = 6):
        """Tap a key: hold it for `hold` frames, then release for `after` frames."""
        self.run(hold, [key])
        self.run(after)

    def frame(self):
        """The last video frame as a PIL RGB image at native resolution (160x144)."""
        from PIL import Image

        if self._frame is None:
            raise RuntimeError("no frame yet; call run() first")
        data, w, h, pitch = self._frame
        if self._pixel_format == 1:  # XRGB8888
            img = Image.frombuffer("RGBA", (w, h), data, "raw", "BGRA", pitch, 1)
            return img.convert("RGB")
        mode = "BGR;16" if self._pixel_format == 2 else "BGR;15"
        return Image.frombuffer("RGB", (w, h), data, "raw", mode, pitch, 1)

    def sample_rate(self) -> float:
        """The core's audio sample rate (retro_get_system_av_info)."""
        class _AV(C.Structure):
            _fields_ = [("bw", C.c_uint), ("bh", C.c_uint), ("mw", C.c_uint), ("mh", C.c_uint), ("aspect", C.c_float),
                        ("fps", C.c_double), ("rate", C.c_double)]
        av = _AV()
        self._lib.retro_get_system_av_info(C.byref(av))
        return av.rate

    def save_wav(self, path):
        """Writes the recorded sound as a 16-bit stereo WAV file."""
        import wave
        with wave.open(str(path), "wb") as w:
            w.setnchannels(2)
            w.setsampwidth(2)
            w.setframerate(int(round(self.sample_rate())))
            w.writeframes(bytes(self.audio))

    # -- memory -------------------------------------------------------------

    def wram(self) -> bytes:
        """All of work RAM as the core exposes it (CGB: 32 KiB, bank 0 first)."""
        ptr = self._lib.retro_get_memory_data(_MEMORY_SYSTEM_RAM)
        size = self._lib.retro_get_memory_size(_MEMORY_SYSTEM_RAM)
        return C.string_at(ptr, size)

    def sram(self) -> bytes:
        """Cartridge RAM as the core exposes it (0 = 0xA000, bank 0 first);
        empty if the core exposes none."""
        ptr = self._lib.retro_get_memory_data(_MEMORY_SAVE_RAM)
        size = self._lib.retro_get_memory_size(_MEMORY_SAVE_RAM)
        return C.string_at(ptr, size) if ptr and size else b""

    def sram_write(self, offset: int, data: bytes):
        """Writes cartridge RAM directly (0 = 0xA000), as a save file would hold it."""
        ptr = self._lib.retro_get_memory_data(_MEMORY_SAVE_RAM)
        size = self._lib.retro_get_memory_size(_MEMORY_SAVE_RAM)
        if not ptr or offset < 0 or offset + len(data) > size:
            raise ValueError("write outside cartridge RAM")
        C.memmove(ptr + offset, data, len(data))

    def wram_write(self, offset: int, data: bytes):
        ptr = self._lib.retro_get_memory_data(_MEMORY_SYSTEM_RAM)
        size = self._lib.retro_get_memory_size(_MEMORY_SYSTEM_RAM)
        if offset < 0 or offset + len(data) > size:
            raise ValueError("write outside WRAM")
        C.memmove(ptr + offset, data, len(data))

    def find(self, magic: bytes) -> int | None:
        """WRAM offset of `magic` (0 = 0xC000), or None."""
        i = self.wram().find(magic)
        return None if i < 0 else i
