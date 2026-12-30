#!/usr/bin/env python3
"""Drive the example through normal EditorHost input and observe live authoritative state."""
import argparse
import base64
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time

Samples = Path(__file__).resolve().parents[2] / "samples"
sys.path.insert(0, str(Samples / "TerrainQuarry"))
from BuildProject import EditorHost

Observer = r"""
local World, Actors = game.Workspace, game:GetService("Players")
local V, P = Vector3.new, Vector2.new
local Rock = World.Quarry
local Stage, Cell = 0, nil
local Seen, Previous, Stable = {}, nil, 0
local LastCaption
local function Advance()
    Stage += 1
    print("[GridWorkshop:Observer] stage " .. Stage)
end
game:GetService("RunService").PostSimulation:Connect(function()
    local Player = Actors.LocalPlayer
    local Actor = if Player then Player.Character else nil
    local Board = World:FindFirstChild("WorkMeter")
    if not Actor or not Actor.RootPart or not Board or Actor.Position.Y > 3 or Stage == 8 then return end
    if Viewport and Actor.Grounded and (Stage == 1 or Stage == 2 or Stage == 4) and not Seen[Stage] then
        local Hud = Player.PlayerGui and Player.PlayerGui:FindFirstChild("WorkshopTools")
        local Sight = Hud and Hud:FindFirstChild("Sight")
        local Caption = Hud and Hud:FindFirstChild("Target")
        local Label = ({"^Stone +0/2", "^Stone +1/2", "", "^Brick +0/1"})[Stage]
        if Caption and Caption.Text ~= LastCaption then
            LastCaption = Caption.Text
            print("[GridWorkshop:Caption] " .. LastCaption)
        end
        if Sight and Sight.Visible and Caption and string.match(Caption.Text, Label) and Sight.AbsoluteSize.X >= 20 then
            local Center = Sight.AbsolutePosition + Sight.AbsoluteSize * .5
            -- PostSimulation can observe the previous frame's UI on landing.
            -- Require three matching projected centers before sampling either material.
            Stable = if Center == Previous then Stable + 1 else 1
            Previous = Center
            if Stable >= 3 then
                print(string.format("[GridWorkshop:Sight] %d %d %d", Stage, math.round(Center.X), math.round(Center.Y)))
                Seen[Stage], Previous, Stable = true, nil, 0
            end
        end
    end
    if not Cell then
        -- Lock the target only once the miner has landed. While falling, the
        -- first visible row can be one above the sight used by the first hit.
        if not Actor.Grounded then return end
        local Eye = Actor.Position + V(0,.4,0)
        local Hit = Rock:Raycast(Eye, Actor.CFrame.LookVector * 9)
        if not Hit then return end
        Cell = V(0, Hit.Cell.Y, -5)
        assert(Hit.Cell.X == 0 and Hit.FaceNormal == V(0,0,1), "unexpected spawn facing")
    end
    local Next = Cell - V(0,0,1)
    local Last = Next - V(0,0,1)
    local Front, Middle = Rock:GetBlock(Cell), Rock:GetBlock(Next)
    if Replay then
        if Stage == 0 then
            assert(not Front and not Middle and Rock:GetBlock(Last).Definition == "Stone")
            assert(Rock:GetValue(Last, "wear") == 1, "partial damage was not restored")
            Advance()
        end
        return
    end
    local Meter = PixelGrid.new(Board, V(0,0,0), P(10,4))
    local function Lit(X) return Meter:GetPixel(P(X,1)).Definition == "project:jade" end
    if Stage == 0 and Front and Front.Definition == "Stone" and not Lit(1) then Advance()
    elseif Stage == 1 and Front and Rock:GetValue(Cell, "wear") == 1 and Lit(4) and not Lit(5) then Advance()
    elseif Stage == 2 and not Front and Middle and Lit(8) then Advance()
    elseif Stage == 3 and Front and Front.Definition == "Brick" and Rock:GetValue(Cell, "wear") == 0 and not Lit(1) then Advance()
    elseif Stage == 4 and not Front and Middle and Lit(8) then Advance()
    elseif Stage == 5 and Middle and Middle.Definition == "Brick" and not Lit(1) then Advance()
    elseif Stage == 6 and not Middle and Lit(8) then Advance()
    elseif Stage == 7 and Rock:GetValue(Last, "wear") == 1 and Lit(4) then Advance() end
end)
"""


def Verify(Executable, Project, Durable, Replay=False, Viewport=False):
    with EditorHost(Executable) as Host:
        Host.Call("Handshake")
        Host.Call("OpenProject", Root=Project.as_posix())
        Snapshot = Host.Call("GetSnapshot")["Snapshot"]
        Space = next(Row["Id"] for Row in Snapshot["Objects"] if Row["ClassName"] == "Workspace")
        Quarry = next(Row["Id"] for Row in Snapshot["Objects"] if Row["Name"] == "Quarry")
        Script = next(Row for Row in Host.Call("GetSchema")["Definitions"]
                      if Row["Kind"] == "Class" and Row["Namespace"] == "Engine" and Row["Name"] == "Script")
        Source = f"local Replay, Viewport = {str(Replay).lower()}, {str(Viewport).lower()}\n" + Observer
        Host.Call("CreateInstance", ClassSchemaId=Script["SchemaId"], DefinitionVersion=Script["DefinitionVersion"],
                  Parent=Space, Name="WorkshopObserver", InitialSource=Source)
        if Viewport:
            Host.Call("ConfigureViewport", Width=960, Height=540)
        Started = Host.Call("StartPlaySession", PersistenceMode="Persistent" if Durable else "Disabled")
        Session = Started["PlaySessionId"]
        Messages = []

        def Collect(Packet):
            for Item in Packet.get("Diagnostics", []):
                if Item.get("Severity") == "Error":
                    raise RuntimeError(str(Item))
                Messages.append(Item.get("Message", ""))

        def Wait(Marker, Count=1):
            Limit = time.monotonic() + 12
            while sum(Marker in Message for Message in Messages) < Count:
                if time.monotonic() > Limit:
                    raise RuntimeError(f"Missing {Marker} x{Count}. Diagnostics {Messages[-20:]}")
                time.sleep(.04)
                Collect(Host.Call("PollPlayDiagnostics", PlaySessionId=Session))

        def Look(Stage):
            Tag = f"[GridWorkshop:Sight] {Stage} "
            Wait(Tag)
            X, Y = map(int, next(Line.split(Tag)[1] for Line in Messages if Tag in Line).split())
            Frame = Host.Call("CaptureViewport")
            if (Frame["Mode"], Frame["PlaySessionId"], Frame["Format"], Frame["Width"], Frame["Height"]) != (
                    "Play", Session, "RGB8", 960, 540):
                raise RuntimeError("Expected the live workshop viewport")
            Data = base64.b64decode(Frame["Pixels"], validate=True)
            if len(Data) != 960 * 540 * 3 or not (5 <= X < 955 and 5 <= Y < 535):
                raise RuntimeError("Invalid target bounds")
            # Interior only, clear of both the HUD corners and the meter.
            Red = 0
            for Row in range(Y - 5, Y + 5):
                for Column in range(X - 5, X + 5):
                    Offset = (Row * 960 + Column) * 3
                    R, G, B = Data[Offset:Offset + 3]
                    Red += R > max(G, B) + 16
            print(f"[GridWorkshop:Viewport] stage={Stage} center={X},{Y} brickPixels={Red}/100")
            return X, Y, Red

        try:
            Collect(Started)
            Wait("[GridWorkshop:Tool] Ready")
            Wait("[GridWorkshop:Observer] stage 1")
            if Viewport:
                Stone = Look(1)
            if Replay:
                Wait("[GridWorkshop:Save] restored")
            else:
                for Index, Key in enumerate("eeberee", 1):
                    time.sleep(.17)
                    for State in ("Pressed", "Released"):
                        Host.Call("SendPlayInput", PlaySessionId=Session, Type="Key", Logical=ord(Key),
                                  Physical=ord(Key) - ord("a") + 4, State=State)
                        time.sleep(.04)
                    Wait(f"[GridWorkshop:Observer] stage {Index + 1}")
                    if Viewport and Index == 1 and Look(2) != Stone:
                        raise RuntimeError("First hit should change wear without replacing stone")
                    if Viewport and Index == 3:
                        Brick = Look(4)
                        if Stone[:2] != Brick[:2] or Stone[2] > 5 or Brick[2] < 90:
                            raise RuntimeError("Target is obscured or sight is off the placed brick")
                    if Durable:
                        Wait("[GridWorkshop:Save] committed", Index)
        finally:
            Collect(Host.Call("StopPlaySession", PlaySessionId=Session))
        Events = [Message.split("[GridWorkshop:Tool] ")[1] for Message in Messages
                  if "[GridWorkshop:Tool] " in Message and "Ready" not in Message]
        Expected = [] if Replay else ["Damaged", "Broken", "Placed", "Broken", "Replaced", "Broken", "Damaged"]
        if Events != Expected:
            raise RuntimeError(f"Tool event mismatch {Events}")
        for Y in range(8):
            Cell = Host.Call("ReadBlockGridCell", Scope=Snapshot["Cursor"]["Scope"], Object=Quarry, Cell=[0, Y, -5])
            if Cell["Definition"] != "Stone":
                raise RuntimeError("Runtime edits leaked into the source project")
        print("[GridWorkshop:Play]", "restored in new process" if Replay else " ".join(Events))


if __name__ == "__main__":
    Parser = argparse.ArgumentParser(description=__doc__)
    Parser.add_argument("--engine", type=Path, required=True)
    Mode = Parser.add_mutually_exclusive_group()
    Mode.add_argument("--durable", action="store_true")
    Mode.add_argument("--viewport", action="store_true", help="Check the visible brick beneath the sample sight")
    Mode.add_argument("--session", type=Path, help="Run the network fixture on the same fresh project")
    Args = Parser.parse_args()
    Engine = Args.engine.resolve(strict=True)
    with tempfile.TemporaryDirectory(prefix="workshop-") as Directory:
        Root = Path(Directory)
        Project = Root / "Workshop"
        subprocess.run([sys.executable, "-B", str(Samples / "GridWorkshop" / "BuildProject.py"),
                        "--engine", str(Engine), "--project", str(Project)], check=True, timeout=60)
        if Args.session:
            subprocess.run([str(Args.session.resolve(strict=True)), str(Project)], check=True, timeout=45)
            sys.exit(0)
        if Args.durable:
            (Root / "Data").mkdir()
            os.environ["GARGANTUAN_STUDIO_PLAY_DATA_ROOT"] = str(Root / "Data")
        Verify(Engine, Project, Args.durable, Viewport=Args.viewport)
        if Args.durable:
            Verify(Engine, Project, True, Replay=True)
