#!/usr/bin/env python3
"""Execute the optional authored mixed-workload verification in production Play."""
import argparse
import base64
import hashlib
import json
from pathlib import Path
import sys
import struct
import time
import zlib

Sources = Path(__file__).resolve().parent
sys.path.insert(0, str(Sources.parent / "TerrainQuarry"))
from BuildProject import EditorHost

Parser = argparse.ArgumentParser(description=__doc__)
Parser.add_argument("--engine", type=Path, required=True)
Parser.add_argument("--project", type=Path, required=True)
Parser.add_argument("--output", type=Path, required=True)
Parser.add_argument("--capture", type=Path, help="Capture actual native GPU viewport pixels after the workload")
Args = Parser.parse_args()
Messages = []
Started = time.monotonic()
try:
    with EditorHost(Args.engine.resolve(strict=True)) as Host:
        Host.Call("Handshake")
        Host.Call("OpenProject", Root=Args.project.resolve(strict=True).as_posix())
        if Args.capture:
            Host.Call("ConfigureViewport", Width=960, Height=540)
        Packet = Host.Call("StartPlaySession", PersistenceMode="Disabled")
        Session = Packet["PlaySessionId"]
        try:
            while time.monotonic() - Started < 35:
                for Entry in Packet.get("Diagnostics", []):
                    Messages.append(Entry)
                    if Entry.get("Severity") == "Error":
                        raise RuntimeError(Entry)
                if any("[Physics:Showcase] PASS" in Row.get("Message", "") for Row in Messages):
                    if Args.capture:
                        Frame = Host.Call("CaptureViewport")
                        Pixels = base64.b64decode(Frame["Pixels"], validate=True)
                        Width, Height = Frame["Width"], Frame["Height"]
                        if Frame["Format"] != "RGB8" or len(Pixels) != Width * Height * 3 or Frame["Mode"] != "Play":
                            raise RuntimeError("Native Play capture returned an invalid pixel frame")
                        def Chunk(Kind, Data):
                            return struct.pack(">I", len(Data)) + Kind + Data + struct.pack(">I", zlib.crc32(Kind + Data))
                        Scanlines = b"".join(b"\0" + Pixels[Y*Width*3:(Y+1)*Width*3] for Y in range(Height))
                        Args.capture.write_bytes(b"\x89PNG\r\n\x1a\n" +
                            Chunk(b"IHDR", struct.pack(">IIBBBBB", Width, Height, 8, 2, 0, 0, 0)) +
                            Chunk(b"IDAT", zlib.compress(Scanlines)) + Chunk(b"IEND", b""))
                        Messages.append({"Severity": "Information", "Message": "Native GPU Play capture saved",
                                         "Width": Width, "Height": Height, "FrameNumber": Frame["FrameNumber"],
                                         "PixelSHA256": hashlib.sha256(Pixels).hexdigest()})
                    break
                time.sleep(.1)
                Packet = Host.Call("PollPlayDiagnostics", PlaySessionId=Session)
            else:
                raise RuntimeError("Mixed native verification did not finish within 35 seconds")
        finally:
            Stopped = Host.Call("StopPlaySession", PlaySessionId=Session)
            if Stopped.get("State") != "Stopped":
                raise RuntimeError("The native Play session did not stop")
            for Entry in Stopped.get("Diagnostics", []):
                Messages.append(Entry)
                if Entry.get("Severity") == "Error":
                    raise RuntimeError(Entry)
            Messages.append({"Severity": "Information", "Message": "Native Play session stopped without error diagnostics"})
except Exception as Error:
    Result = {"Status": "Failed", "Error": str(Error)}
else:
    Result = {"Status": "Passed"}
Result.update(EngineSHA256=hashlib.sha256(Args.engine.read_bytes()).hexdigest(),
              Project=Args.project.resolve().as_posix(), ElapsedSeconds=time.monotonic() - Started,
              Diagnostics=Messages)
Args.output.write_text(json.dumps(Result, indent=2) + "\n", encoding="utf-8")
print(json.dumps(Result))
raise SystemExit(0 if Result["Status"] == "Passed" else 1)
