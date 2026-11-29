"""Bounded Steamworks SDK/Web API development qualification; never stores proof material.

This probes the actual Steam client and official secure backend APIs. It is not
an Engine/Node admission test, public internet game test or Workshop import test.
An SDK path, project AppID and protected publisher-key file are trusted operator
inputs. No Steam application configuration or published content is changed.
"""
import argparse
import ctypes as C
import hashlib
import json
import os
from pathlib import Path
import subprocess
import time
import urllib.error
import urllib.parse
import urllib.request


class Callback(C.Structure):
    _fields_ = [("User", C.c_int), ("Id", C.c_int), ("Data", C.c_void_p), ("Size", C.c_int)]


class TicketReply(C.Structure):
    _fields_ = [("Handle", C.c_uint32), ("Result", C.c_int), ("Size", C.c_int), ("Bytes", C.c_ubyte * 2560)]


class NoRedirect(urllib.request.HTTPRedirectHandler):
    def redirect_request(self, Request, File, Code, Message, Headers, Url):
        return None


def Bind(Library, Name, Result, *Arguments):
    Function = getattr(Library, Name)
    Function.restype, Function.argtypes = Result, list(Arguments)
    return Function


def Web(Method, Parameters):
    # Official GET endpoints, fixed HTTPS origin, no request/URL logging.
    if os.name == "nt":
        # Use the Windows certificate chain engine. Bare Python distributions
        # may lack roots/intermediate fetching; never disable TLS verification.
        Script = r"""
$ErrorActionPreference='Stop'
try {
    $InputDoc=[Console]::In.ReadToEnd() | ConvertFrom-Json
    $Allowed=@('ISteamUserAuth/AuthenticateUserTicket/v1/','ISteamUser/CheckAppOwnership/v4/')
    if ($InputDoc.Method -notin $Allowed) { throw 'Invalid method' }
    $Pairs=foreach($Property in $InputDoc.Parameters.PSObject.Properties) {
        [Uri]::EscapeDataString($Property.Name)+'='+[Uri]::EscapeDataString([string]$Property.Value)
    }
    $Uri='https://partner.steam-api.com/'+$InputDoc.Method+'?'+($Pairs -join '&')
    $Response=Invoke-WebRequest -Uri $Uri -UseBasicParsing -TimeoutSec 8 -MaximumRedirection 0
    if ($Response.RawContentLength -gt 65536 -or $Response.Content.Length -gt 65536) {
        [Console]::Out.Write('{"Transport":"Oversized"}')
    } else { [Console]::Out.Write($Response.Content) }
} catch {
    if ($_.Exception.Response) {
        [Console]::Out.Write('{"Transport":"Http","Status":'+[int]$_.Exception.Response.StatusCode+'}')
    } else { [Console]::Out.Write('{"Transport":"Unavailable"}') }
}
"""
        PowerShell = Path(os.environ.get("SystemRoot", r"C:\Windows")) / "System32/WindowsPowerShell/v1.0/powershell.exe"
        try:
            Reply = subprocess.run([str(PowerShell), "-NoProfile", "-NonInteractive", "-Command", Script],
                input=json.dumps({"Method": Method, "Parameters": Parameters}), capture_output=True,
                text=True, timeout=12, creationflags=subprocess.CREATE_NO_WINDOW)
            if Reply.returncode or len(Reply.stdout.encode("utf-8")) > 65536:
                return {"Transport": "Unavailable"}
            Result = json.loads(Reply.stdout)
            return Result if isinstance(Result, dict) else {"Transport": "InvalidResponse"}
        except Exception:
            return {"Transport": "Unavailable"}
    Request = urllib.request.Request("https://partner.steam-api.com/" + Method + "?" +
        urllib.parse.urlencode(Parameters), method="GET")
    try:
        with urllib.request.build_opener(NoRedirect()).open(Request, timeout=8) as Response:
            Body = Response.read(65537)
            if len(Body) > 65536:
                return {"Transport": "Oversized"}
            Result = json.loads(Body)
            return Result if isinstance(Result, dict) else {"Transport": "InvalidResponse"}
    except urllib.error.HTTPError as Error:
        return {"Transport": "Http", "Status": Error.code}
    except Exception as Error:
        # Never stringify urllib exceptions: they may include request details.
        return {"Transport": "Unavailable", "FailureType": type(getattr(Error, "reason", Error)).__name__}


def AuthSummary(Response, Expected):
    Params = Response.get("response", {}).get("params", {})
    Error = Response.get("response", {}).get("error", {})
    Subject = str(Params.get("steamid", ""))
    return {"Authenticated": Params.get("result") == "OK" and Subject == Expected,
        "Result": Params.get("result", ""), "ErrorCode": Error.get("errorcode"),
        "Transport": Response.get("Transport"), "HttpStatus": Response.get("Status"),
        "FailureType": Response.get("FailureType")}


def Run(Arguments):
    if os.name != "nt":
        return {"Status": "UnsupportedProbeHost"}
    # Disable OS crash/open-file dialogs in this disposable, windowless process.
    C.windll.kernel32.SetErrorMode(0x0001 | 0x0002 | 0x8000)
    os.environ["SteamAppId"] = str(Arguments.app_id)
    os.environ["SteamGameId"] = str(Arguments.app_id)
    LibraryPath = Arguments.sdk / "redistributable_bin/win64/steam_api64.dll"
    Library = C.CDLL(str(LibraryPath.resolve()))
    Init = Bind(Library, "SteamAPI_InitFlat", C.c_int, C.c_void_p)
    Shutdown = Bind(Library, "SteamAPI_Shutdown", None)
    Diagnostic = C.create_string_buffer(1024)
    Code = Init(Diagnostic)
    Receipt = {"SdkLibrarySha256": hashlib.sha256(LibraryPath.read_bytes()).hexdigest(),
        "AppId": Arguments.app_id, "InitResult": Code,
        "Scope": "Steam SDK and official Web APIs; not Engine/Node admission"}
    if Code:
        # SDK messages can contain account/host details; retain only its result.
        return dict(Receipt, Status="SteamInitializationUnavailable")
    Handle = 0
    try:
        User = Bind(Library, "SteamAPI_SteamUser_v023", C.c_void_p)()
        Utils = Bind(Library, "SteamAPI_SteamUtils_v011", C.c_void_p)()
        Apps = Bind(Library, "SteamAPI_SteamApps_v009", C.c_void_p)()
        if not User or not Utils or not Apps:
            return dict(Receipt, Status="RequiredInterfaceUnavailable")
        GetApp = Bind(Library, "SteamAPI_ISteamUtils_GetAppID", C.c_uint32, C.c_void_p)
        LoggedOn = Bind(Library, "SteamAPI_ISteamUser_BLoggedOn", C.c_bool, C.c_void_p)
        SteamId = Bind(Library, "SteamAPI_ISteamUser_GetSteamID", C.c_uint64, C.c_void_p)
        Subject = str(SteamId(User))
        Receipt.update(EffectiveAppId=GetApp(Utils), LoggedOn=LoggedOn(User),
            SubjectSha256=hashlib.sha256(Subject.encode("ascii")).hexdigest())
        if Receipt["EffectiveAppId"] != Arguments.app_id or not Receipt["LoggedOn"]:
            return dict(Receipt, Status="WrongApplicationOrOffline")
        Receipt["LocalSubscription"] = Bind(Library, "SteamAPI_ISteamApps_BIsSubscribedApp", C.c_bool,
            C.c_void_p, C.c_uint32)(Apps, Arguments.app_id)
        Key = Arguments.key_file.read_text(encoding="utf-8").strip()
        if len(Key) != 32 or any(Byte not in "0123456789abcdefABCDEF" for Byte in Key):
            return dict(Receipt, Status="InvalidProtectedKeyFile")
        Ownership = Web("ISteamUser/CheckAppOwnership/v4/", {
            "key": Key, "steamid": Subject, "appid": Arguments.app_id})
        Receipt["Ownership"] = {"OwnsApp": Ownership.get("appownership", {}).get("ownsapp"),
            "Transport": Ownership.get("Transport"), "HttpStatus": Ownership.get("Status"),
            "FailureType": Ownership.get("FailureType")}
        Bind(Library, "SteamAPI_ManualDispatch_Init", None)()
        Pipe = Bind(Library, "SteamAPI_GetHSteamPipe", C.c_int)()
        Frame = Bind(Library, "SteamAPI_ManualDispatch_RunFrame", None, C.c_int)
        Next = Bind(Library, "SteamAPI_ManualDispatch_GetNextCallback", C.c_bool, C.c_int, C.POINTER(Callback))
        Free = Bind(Library, "SteamAPI_ManualDispatch_FreeLastCallback", None, C.c_int)
        Cancel = Bind(Library, "SteamAPI_ISteamUser_CancelAuthTicket", None, C.c_void_p, C.c_uint32)
        for _ in range(25):
            Frame(Pipe)
            time.sleep(0.02)
        Handle = Bind(Library, "SteamAPI_ISteamUser_GetAuthTicketForWebApi", C.c_uint32,
            C.c_void_p, C.c_char_p)(User, Arguments.identity.encode("utf-8"))
        Receipt["TicketHandleValid"] = Handle != 0
        Ticket = None
        Deadline = time.monotonic() + 15
        while Handle and time.monotonic() < Deadline and Ticket is None:
            Frame(Pipe)
            Message = Callback()
            while Next(Pipe, C.byref(Message)):
                try:
                    if Message.Id == 168 and Message.Size == C.sizeof(TicketReply):
                        Reply = TicketReply.from_buffer_copy(C.string_at(Message.Data, Message.Size))
                        if Reply.Handle == Handle:
                            Receipt["TicketResult"] = Reply.Result
                            if Reply.Result == 1 and 0 < Reply.Size <= 2560:
                                Ticket = bytes(Reply.Bytes[:Reply.Size]).hex()
                finally:
                    Free(Pipe)
            if Ticket is None:
                time.sleep(0.02)
        if Ticket is None:
            return dict(Receipt, Status="TicketUnavailable")
        def Authenticate(Value, Identity=Arguments.identity):
            return AuthSummary(Web("ISteamUserAuth/AuthenticateUserTicket/v1/", {
                "key": Key, "appid": Arguments.app_id, "ticket": Value, "identity": Identity}), Subject)
        Receipt["Authentication"] = Authenticate(Ticket)
        if not Receipt["Authentication"]["Authenticated"]:
            return dict(Receipt, Status="TrustedVerificationUnavailableOrRejected")
        for Kind, Executable, Test in (("Authentication", Arguments.node_auth_probe, "TestLiveSteamWebAPIAuthentication"),
                ("Ownership", Arguments.node_entitlement_probe, "TestLiveSteamAppOwnership")):
            if Executable is None:
                continue
            Environment = os.environ.copy()
            Environment.update(GARGANTUAN_STEAM_LIVE_TEST="1", GARGANTUAN_STEAM_WEB_API_KEY=Key,
                GARGANTUAN_STEAM_APP_ID=str(Arguments.app_id), GARGANTUAN_STEAM_WEB_API_TICKET=Ticket,
                GARGANTUAN_STEAM_TICKET_IDENTITY=Arguments.identity, GARGANTUAN_STEAM_EXPECTED_ID=Subject,
                GARGANTUAN_STEAM_ENTITLEMENT_LIVE_TEST="1", GARGANTUAN_STEAM_ENTITLEMENT_STEAM_ID=Subject,
                GARGANTUAN_STEAM_ENTITLEMENT_APP_ID=str(Arguments.app_id), GARGANTUAN_STEAM_ENTITLEMENT_EXPECTED_OWNERSHIP="true")
            Probe = subprocess.run([str(Executable.resolve()), "-test.run=^" + Test + "$", "-test.v"],
                env=Environment, capture_output=True, text=True, timeout=20, creationflags=subprocess.CREATE_NO_WINDOW)
            Receipt["Node" + Kind] = {"ExitCode": Probe.returncode,
                "Passed": Probe.returncode == 0 and "--- PASS: " + Test in Probe.stdout and "--- SKIP:" not in Probe.stdout,
                "ExecutableSha256": hashlib.sha256(Executable.read_bytes()).hexdigest()}
            # Proof material is only in the trusted child environment, never
            # command arguments, logs, packages, public results or durable files.
            Environment.clear()
        Receipt["InvalidTicket"] = Authenticate("00" * 32)
        Receipt["WrongIdentity"] = Authenticate(Ticket, Arguments.identity + "-wrong")
        Receipt["RepeatedTicket"] = Authenticate(Ticket)
        Cancel(User, Handle)
        Handle = 0
        # Cancellation is asynchronous; record actual API result, never assume denial.
        for _ in range(50):
            Frame(Pipe)
            time.sleep(0.02)
        Receipt["CancelledTicket"] = Authenticate(Ticket)
        Receipt["Status"] = "LiveProbeCompleted"
        return Receipt
    finally:
        if Handle:
            Bind(Library, "SteamAPI_ISteamUser_CancelAuthTicket", None, C.c_void_p, C.c_uint32)(User, Handle)
        Shutdown()


if __name__ == "__main__":
    Parser = argparse.ArgumentParser(description=__doc__)
    Parser.add_argument("--sdk", type=Path, required=True)
    Parser.add_argument("--app-id", type=int, required=True)
    Parser.add_argument("--key-file", type=Path, required=True)
    Parser.add_argument("--identity", default="gargantuan-player-auth")
    Parser.add_argument("--node-auth-probe", type=Path)
    Parser.add_argument("--node-entitlement-probe", type=Path)
    Parser.add_argument("--output", type=Path, required=True)
    Args = Parser.parse_args()
    if not 0 < Args.app_id < 2**32 or not 0 < len(Args.identity.encode("utf-8")) <= 128 or Args.output.exists():
        raise SystemExit("[Platform:SteamQualification] Invalid arguments or existing receipt")
    try:
        Result = Run(Args)
    except Exception as Error:
        Result = {"Status": "ProbeFailed", "ExceptionType": type(Error).__name__}
    Args.output.parent.mkdir(parents=True, exist_ok=True)
    Args.output.write_text(json.dumps(Result, indent=2) + "\n", encoding="utf-8")
    print("[Platform:SteamQualification] " + Result["Status"])
