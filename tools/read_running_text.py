"""Save the code section of the running Fallout4.exe 1.10.163, for gen_signatures.py and test_hooks.
Usage: start the game, wait for the main menu, then: python tools/read_running_text.py <text.bin>

Steam keeps that exe's code encrypted on disk, so it can only be read while the game runs. This only reads.
The result is part of the game: keep it out of the repository and don't share it."""
import ctypes as C, ctypes.wintypes as W, re, subprocess, sys

TEXT, SIZE = 0x1000, 0x2C0B000
PROBE = (0xFB180, bytes.fromhex("415441574883ec58803d"))  # start of TES::ShowLoadingMenu

def main(out):
    listing = subprocess.run(["tasklist", "/fi", "imagename eq Fallout4.exe", "/fo", "csv", "/nh"], capture_output=True, text=True).stdout
    pid = re.search(r'"Fallout4\.exe","(\d+)"', listing)
    if not pid:
        sys.exit("Fallout4.exe is not running")
    kernel, psapi = C.WinDLL("kernel32", use_last_error=True), C.WinDLL("psapi")
    kernel.OpenProcess.restype = W.HANDLE
    kernel.ReadProcessMemory.argtypes = [W.HANDLE, C.c_void_p, C.c_void_p, C.c_size_t, C.POINTER(C.c_size_t)]
    psapi.EnumProcessModules.argtypes = [W.HANDLE, C.c_void_p, W.DWORD, C.POINTER(W.DWORD)]
    process = kernel.OpenProcess(0x0410, False, int(pid[1]))  # query, read
    module, needed = (C.c_void_p * 1)(), W.DWORD()
    if not process or not psapi.EnumProcessModules(process, module, 8, C.byref(needed)):
        sys.exit("could not open the game")
    text, got = C.create_string_buffer(SIZE), C.c_size_t()
    if not kernel.ReadProcessMemory(process, module[0] + TEXT, text, SIZE, C.byref(got)):
        sys.exit("could not read the game")
    at = PROBE[0] - TEXT
    if text.raw[at:at + len(PROBE[1])] != PROBE[1]:
        sys.exit("not 1.10.163, or still starting up")
    with open(out, "wb") as f:
        f.write(text.raw)
    print("saved", out)

main(*sys.argv[1:2])
