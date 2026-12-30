# Copyright (c) 2026 Team Fireworks
# SPDX-License-Identifier: MPL-2.0
"""Read-only Windows telemetry for isolated GridHardware tests. No tuning or service changes."""
import ctypes as C
from ctypes import wintypes as W
import re
import time
from pathlib import Path


class LastInput(C.Structure):
    _fields_ = [("Size", W.UINT), ("Tick", W.DWORD)]


class MemoryStatus(C.Structure):
    _fields_ = [("Size", W.DWORD), ("Load", W.DWORD), ("Total", C.c_ulonglong),
                ("Free", C.c_ulonglong), ("Reserved", C.c_ulonglong * 5)]


def PhysicalFree():
    State = MemoryStatus()
    State.Size = C.sizeof(State)
    Require(Kernel.GlobalMemoryStatusEx(C.byref(State)), "system memory unavailable")
    return State.Free // 1048576


class Adapter(C.Structure):
    Text = C.c_char * 256
    _fields_ = [("Size", C.c_int), ("Index", C.c_int), ("Id", Text),
                ("Bus", C.c_int), ("Device", C.c_int), ("Function", C.c_int), ("Vendor", C.c_int),
                ("Name", Text), ("Display", Text), ("Present", C.c_int), ("Exist", C.c_int),
                ("Path", Text), ("Driver", Text), ("PNP", Text), ("Screen", C.c_int)]


class PMLog(C.Structure):
    _fields_ = [("Size", C.c_int), ("Sensor", (C.c_int * 2) * 256)]


def Require(Value, Message):
    if not Value:
        raise RuntimeError(Message)


System32 = Path(r"C:\Windows\System32")
Kernel = C.WinDLL(str(System32 / 'kernel32.dll'))
Kernel.SetErrorMode(0x8003)  # Only this process and its children. No dialog on a failed test.
Kernel.GetTickCount.restype = W.DWORD
User = C.WinDLL(str(System32 / 'user32.dll'))
Shell = C.WinDLL(str(System32 / 'shell32.dll'))


def IdleSeconds():
    Data = LastInput(C.sizeof(LastInput), 0)
    Require(User.GetLastInputInfo(C.byref(Data)), "cannot read session idle time")
    Age = (Kernel.GetTickCount() - Data.Tick) & 0xffffffff
    return Age / 1000 if Age < 2147483648 else 0


class CounterValue(C.Structure):
    _fields_ = [("Status", W.DWORD), ("Value", C.c_double)]


class CounterItem(C.Structure):
    _fields_ = [("Name", W.LPWSTR), ("Data", CounterValue)]


class OtherEngines:
    """Separate application use from the benchmark and Windows kernel copies."""
    @staticmethod
    def Owner(Pid):
        # Record only a coarse classification for an interrupted run.
        if Pid in (0, 4):
            return "System"
        Kernel.OpenProcess.restype = W.HANDLE
        Process = Kernel.OpenProcess(0x1000, False, Pid)
        if not Process:
            return "Unknown"
        try:
            Size = W.DWORD(1024)
            PathText = C.create_unicode_buffer(Size.value)
            if Kernel.QueryFullProcessImageNameW(W.HANDLE(Process), 0, PathText, C.byref(Size)):
                Name = Path(PathText.value).name.lower()
                if Name in ("dwm.exe", "explorer.exe", "systemsettings.exe"):
                    return "Desktop"
                if Name == "gargantuan_grid_hardware_tests.exe":
                    return "Grid"
                return "Application"
            return "Unknown"
        finally:
            Kernel.CloseHandle(W.HANDLE(Process))

    def __init__(self):
        self.Library = C.WinDLL(str(System32 / "pdh.dll"))
        self.Query, self.Counter = W.HANDLE(), W.HANDLE()
        Require(self.Library.PdhOpenQueryW(None, 0, C.byref(self.Query)) == 0, "GPU counter query")
        try:
            PathName = r"\GPU Engine(*)\Utilization Percentage"
            Require(self.Library.PdhAddEnglishCounterW(self.Query, PathName, 0, C.byref(self.Counter)) == 0,
                    "GPU counters unavailable")
            self.Collect()
        except BaseException:
            self.Close()
            raise

    def Collect(self):
        Require(self.Library.PdhCollectQueryData(self.Query) == 0, "GPU counter sample")

    def Read(self, Child):
        self.Collect()
        Size, Count = W.DWORD(), W.DWORD()
        Query = self.Library.PdhGetFormattedCounterArrayW
        Args = (self.Counter, 0x200, C.byref(Size), C.byref(Count))
        # The array can grow during startup. Newly created rate counters may
        # need a second sample. Never substitute zero for an invalid result.
        More, Invalid = 0x800007d2, 0xc0000bba
        Refreshed = False
        for _ in range(3):
            Size.value = 0
            Status = Query(*Args, None) & 0xffffffff
            if Status == More:
                Require(0 < Size.value < 16777216, "GPU counter size")
                Size.value += 262144
                Buffer = C.create_string_buffer(Size.value)
                Status = Query(*Args, Buffer) & 0xffffffff
            if Status == Invalid and not Refreshed:
                Refreshed = True
                time.sleep(.1)
                self.Collect()
            elif Status != More:
                break
        Require(Status == 0 and Count.value > 0, f"GPU counter array {Status:#x}")
        Items = C.cast(Buffer, C.POINTER(CounterItem))
        Loads = []
        SystemCopy = Own = 0.
        for I in range(Count.value):
            Item = Items[I]
            if Item.Data.Status not in (0, 1):
                continue
            Match = re.match(r"pid_(\d+)_", Item.Name)
            if not Match:
                continue
            Pid = int(Match[1])
            Kind = Item.Name.split("engtype_")[-1]
            if Pid == Child:
                Own = max(Own, Item.Data.Value)
            elif Pid in (0, 4) and Kind == "Copy":
                # WDDM can account for the benchmark's own uploads under
                # System. Keep that ambiguous counter separate and require
                # it to settle before starting the next job.
                SystemCopy = max(SystemCopy, Item.Data.Value)
            else:
                Loads.append((Item.Data.Value, Pid, Kind))
        Require(Loads, "no external GPU counters available")
        Load, Pid, Engine = max(Loads)
        return dict(OtherGpu=round(Load, 2), OtherKind=Engine, OwnGpu=round(Own, 2),
                    SystemCopy=round(SystemCopy, 2),
                    OtherOwner=self.Owner(Pid) if Load >= 15 else None)

    def Close(self):
        self.Library.PdhCloseQuery(self.Query)


class Amd:
    """Read sensor values from the installed AMD Display Library for the selected adapter."""
    def __init__(self):
        self.Library = C.WinDLL(str(System32 / "atiadlxx.dll"))
        self.Context = C.c_void_p()
        self.Child = None
        self.Attended = False
        self.Engines = None
        Alloc = C.WINFUNCTYPE(C.c_void_p, C.c_int)
        Crt = C.CDLL(str(System32 / "msvcrt.dll"))
        Crt.malloc.restype = C.c_void_p
        Crt.malloc.argtypes = [C.c_size_t]
        self.Alloc = Alloc(Crt.malloc)
        self.Call("Main_Control_Create", self.Alloc, 1, C.byref(self.Context))
        try:
            Count = C.c_int()
            self.Call("Adapter_NumberOfAdapters_Get", self.Context, C.byref(Count))
            Require(0 < Count.value <= 128, "unexpected adapter count")
            All = (Adapter * Count.value)()
            for Item in All:
                Item.Size = C.sizeof(Adapter)
            self.Call("Adapter_AdapterInfo_Get", self.Context, All, C.sizeof(All))
            Options = [A for A in All if A.Present and b"RX 7900 XT" in A.Name and b"XTX" not in A.Name]
            Require(Options and len({A.Bus for A in Options}) == 1, "expected one RX 7900 XT")
            self.Index = Options[0].Index
            self.Name = Options[0].Name.decode("ascii", errors="replace")
            self.Bus = Options[0].Bus
            self.Engines = OtherEngines()
        except BaseException:
            self.Close()
            raise

    def Call(self, Function, *Args):
        Status = getattr(self.Library, "ADL2_" + Function)(*Args)
        Require(Status == 0, f"AMD {Function} unavailable ({Status})")

    def Read(self):
        Log = PMLog()
        Log.Size = C.sizeof(PMLog)
        self.Call("New_QueryPMLogData_Get", self.Context, self.Index, C.byref(Log))
        Used = C.c_int()
        self.Call("Adapter_DedicatedVRAMUsage_Get", self.Context, self.Index, C.byref(Used))
        def Value(I):
            Valid, Data = Log.Sensor[I]
            return Data if Valid else None
        return dict(Edge=Value(8), Hot=Value(27), VramTemp=Value(9), Clock=Value(1),
                    **self.Engines.Read(self.Child),
                    Busy=Value(19), Power=Value(23), Fan=Value(14), UsedMiB=Used.value)

    def Close(self):
        if self.Engines:
            self.Engines.Close()
            self.Engines = None
        if self.Context:
            self.Call("Main_Control_Destroy", self.Context)
            self.Context = None


class Memory(C.Structure):
    _fields_ = [("Total", C.c_ulonglong), ("Free", C.c_ulonglong), ("Used", C.c_ulonglong)]


class Utilization(C.Structure):
    _fields_ = [("Gpu", W.UINT), ("Memory", W.UINT)]


class Nvidia:
    """NVML, including the adapter's total usage under WDDM, never a per-process estimate."""
    def __init__(self):
        self.Library = C.WinDLL(str(System32 / "nvml.dll"))
        self.Call("Init_v2")
        try:
            Count = W.UINT()
            self.Call("DeviceGetCount_v2", C.byref(Count))
            Require(Count.value == 1, "expected a single NVIDIA adapter")
            self.Device = C.c_void_p()
            self.Call("DeviceGetHandleByIndex_v2", 0, C.byref(self.Device))
            Name = C.create_string_buffer(128)
            self.Call("DeviceGetName", self.Device, Name, len(Name))
            self.Name = Name.value.decode("ascii")
            Require("GTX 1650 SUPER" in self.Name, "wrong NVIDIA adapter")
        except BaseException:
            self.Close()
            raise

    def Call(self, Function, *Args):
        Status = getattr(self.Library, "nvml" + Function)(*Args)
        Require(Status == 0, f"NVML {Function} unavailable ({Status})")

    def Read(self):
        def Number(What, *Args):
            Value = W.UINT()
            self.Call("DeviceGet" + What, self.Device, *Args, C.byref(Value))
            return Value.value
        Mem, Busy = Memory(), Utilization()
        self.Call("DeviceGetMemoryInfo", self.Device, C.byref(Mem))
        self.Call("DeviceGetUtilizationRates", self.Device, C.byref(Busy))
        return dict(Edge=Number("Temperature", 0), Clock=Number("ClockInfo", 0),
                    Busy=Busy.Gpu, Power=Number("PowerUsage") / 1000,
                    UsedMiB=Mem.Used // 1048576, TotalMiB=Mem.Total // 1048576)

    def Close(self):
        self.Call("Shutdown")


def DesktopReady():
    # Do not assume that a quiet remote or noninteractive session means the
    # physical desktop is idle. No window titles or input contents are read.
    Session = W.DWORD()
    Require(Kernel.ProcessIdToSessionId(Kernel.GetCurrentProcessId(), C.byref(Session)), "unknown desktop")
    if not Session.value or Session.value != Kernel.WTSGetActiveConsoleSessionId():
        return False
    User.GetForegroundWindow.restype = W.HWND
    User.GetShellWindow.restype = W.HWND
    Window = User.GetForegroundWindow()
    if not Window or Window == User.GetShellWindow():
        return True
    Class = C.create_unicode_buffer(256)
    if not User.GetClassNameW(W.HWND(Window), Class, len(Class)):
        return False
    if Class.value in ("WorkerW", "Progman", "Shell_TrayWnd"):
        return True
    # Check client area, since a normal maximized window can have a frame
    # that extends outside the work area.
    Monitor = User.MonitorFromWindow
    Monitor.restype = W.HANDLE
    class Info(C.Structure):
        _fields_ = [("Size", W.DWORD), ("Screen", W.RECT), ("Work", W.RECT), ("Flags", W.DWORD)]
    Bounds, Screen = W.RECT(), Info()
    Screen.Size = C.sizeof(Info)
    if not User.GetMonitorInfoW(W.HANDLE(Monitor(W.HWND(Window), 2)), C.byref(Screen)):
        return False
    if not User.GetClientRect(W.HWND(Window), C.byref(Bounds)):
        return False
    return (Bounds.right - Bounds.left < Screen.Screen.right - Screen.Screen.left or
            Bounds.bottom - Bounds.top < Screen.Screen.bottom - Screen.Screen.top)


def Guard(Probe, Data, Initial):
    Desktop = isinstance(Probe, Amd)
    Data["HostFreeMiB"] = PhysicalFree()
    Require(Data["HostFreeMiB"] > (8192 if Desktop else 6144), "low system memory")
    Require(0 < Data["Edge"] < (80 if Desktop else 77), "temperature guard")
    Require(0 <= Data["Busy"] <= 100, "invalid activity")
    if Desktop:
        Require(Data["OtherGpu"] < 18, "competing GPU work")
        Require(0 < Data["UsedMiB"] < 16384, "desktop dedicated VRAM guard")
        Require(0 < Data["Hot"] < 92 and 0 < Data["VramTemp"] < 90, "junction or VRAM guard")
        State = C.c_int()
        Require(Shell.SHQueryUserNotificationState(C.byref(State)) == 0 and State.value != 3, "full-screen 3D game")
        if not Probe.Attended:
            Require(IdleSeconds() >= (60 if Initial else 5) and DesktopReady(), "desktop active")
        if Initial:
            Require(Data["SystemCopy"] < 18, "background system copies")
            Require(Data["Edge"] < 66 and Data["Hot"] < 80 and Data["VramTemp"] < 80 and
                    Data["Busy"] < 16, "desktop busy or warm")
    else:
        Require(Data["TotalMiB"] > 0 and 0 < Data["UsedMiB"] < Data["TotalMiB"] * .82, "VRAM guard")
        if Initial:
            Require(Data["Edge"] < 66 and Data["Busy"] < 40 and Data["Power"] < 35, "worker busy or warm")
