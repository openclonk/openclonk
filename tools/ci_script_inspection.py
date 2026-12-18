#!/usr/bin/env python3
"""Exercise live script inspection against linked content and a scenario override."""

import argparse
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import time

import oc_ctl
from ci_checksum import TIMEOUT_SCALE, keep_log

CTL = Path(__file__).with_name("oc_ctl.py")
PROBE = """#appendto Rock
protected func Hit(x, y) { return _inherited(x, y, ...); }
local ActMap = {
    Probe = { Delay = 1, StartCall = "Hit", PhaseCall = "MissingHook", EndCall = "~OptionalHook" },
    Transition = { StartCall = "MissingHook", EndCall = "MissingHook", AbortCall = "MissingHook" },
    Inactive = { Delay = 0, PhaseCall = "UnusedHook" }
};
"""


def run(build, root, mode):
    session = str(root / "session")

    def ctl(*args, expected=0):
        result = subprocess.run([sys.executable, CTL, "--session", session,
                                 "--timeout", str(30 * TIMEOUT_SCALE), *args],
                                capture_output=True, text=True, timeout=60 * TIMEOUT_SCALE)
        if result.returncode != expected:
            raise RuntimeError(f"{args} returned {result.returncode}\n{result.stdout}\n{result.stderr}")
        return json.loads(result.stdout)

    scenario = root / "Inspection.ocs"
    system = scenario / "System.ocg"
    system.mkdir(parents=True)
    config = scenario / "Scenario.txt"
    settings = "[Head]\nTitle=Inspection\nNoInitialize=true\n[Definitions]\nDefinition1=Objects.ocd\n"
    config.write_text(settings + "SkipDefs=InspectionSkipped=1\n", encoding="utf-8")
    probes = scenario / "Probes.ocd"
    probes.mkdir()
    (probes / "Title.txt").write_text("US:Probe Group\n", encoding="utf-8")
    for name in ("InspectionLoaded", "InspectionSkipped", "InspectionHidden"):
        directory = probes / (name + ".ocd")
        directory.mkdir(parents=True)
        visibility = "HideInCreator=true\n" if name == "InspectionHidden" else ""
        (directory / "DefCore.txt").write_text(
            f"[DefCore]\nid={name}\nVersion=8,0\nCategory=C4D_StaticBack\n{visibility}", encoding="utf-8")
        (directory / "Script.c").write_text("func BeforeReload() {}\n", encoding="utf-8")
    # Invalid definitions must not unlink their neighbors when filtered.
    for name, required in (("MissingDeps", "NoSuchDef;AlsoMissing"), ("NeedsMissing", "MissingDeps")):
        folder = probes / (name + ".ocd")
        folder.mkdir()
        (folder / "DefCore.txt").write_text(
            f"[DefCore]\nid={name}\nVersion=8,0\nCategory=C4D_StaticBack\nRequireDef={required}\n",
            encoding="utf-8")
    loaded = probes / "InspectionLoaded.ocd" / "Script.c"
    # A surviving script must lose the removed definition's included functions.
    (probes / "InspectionHidden.ocd" / "Script.c").write_text("#include InspectionLoaded\n", encoding="utf-8")
    brick = CTL.parents[1] / "planet/Objects.ocd/Environment.ocd/Bricks.ocd/MovingBrick.ocd"
    shutil.copyfile(brick / "SolidMask.png", loaded.parent / "SolidMask.png")
    with (loaded.parent / "DefCore.txt").open("a", encoding="utf-8") as core:
        core.write("Width=40\nHeight=8\nOffset=-20,-4\nSolidMask=0,24,40,8,0,0\n")
    # A second definition uses materials owned by Lorry in its alternate mesh.
    lorry = CTL.parents[1] / "planet/Objects.ocd/Vehicles.ocd/Lorry.ocd"
    for mesh in ("Graphics.mesh", "GraphicsVariant.mesh"):
        shutil.copyfile(lorry / "Graphics.mesh", loaded.parent / mesh)
    shutil.copyfile(lorry / "lorry.skeleton", loaded.parent / "lorry.skeleton")
    probe = system / "Probe.c"
    probe.write_text(PROBE, encoding="utf-8")
    (system / "Search.c").write_text("""
        global func ProbeDefinition() { return InspectionLoaded; }

        global func RemoveSectorLeader(array trio)
        {
            if (this == trio[2] && trio[0]) trio[0]->RemoveObject();
            return GetX();
        }

        global func RemoveEarlierMatch(array seen)
        {
            if (seen[0]) seen[0]->RemoveObject();
            else seen[0] = this;
            return true;
        }

        global func RemoveLeader(array seen)
        {
            PushBack(seen, this);
            if (GetLength(seen) == 3) seen[0]->RemoveObject();
            return true;
        }

        global func VisitRank(array seen)
        {
            if (this == seen[0]) return 0;
            if (this == seen[1]) return 1;
            return 2;
        }

        global func EqualSearchKey() { return 1; }

        global func RemoveOtherMatch(array pair)
        {
            for (var item in pair)
                if (item && item != this) item->RemoveObject();
            return 1;
        }
    """, encoding="utf-8")
    # Keep stdin open on POSIX and retain the actual child so a crash after
    # acknowledging quit cannot be mistaken for successful shutdown.
    args = oc_ctl.build_parser().parse_args([
        "--session", session, "start", "--mode", mode, "--paused", "--build", str(build),
        "--wait-ready", str(15 * TIMEOUT_SCALE), "--seed", "1", str(scenario)])
    proc, started = oc_ctl.start_session(args, stdin=subprocess.PIPE)
    try:
        assert not ctl("script-info", "InspectionSkipped", expected=1)["ok"]
        assert not ctl("defs", "--all", "MissingDeps")["total"]
        assert not ctl("defs", "--all", "NeedsMissing")["total"]
        raw = ctl("defs", "--all", "Inspection")
        assert {d["id"] for d in raw["defs"]} == {"InspectionLoaded", "InspectionHidden"}, raw
        assert all("group" not in d for d in raw["defs"])
        visible = ctl("defs", "--creator", "Inspection")
        assert [(d["id"], d["group"]) for d in visible["defs"]] == [("InspectionLoaded", "Probe Group")], visible
        if mode == "editor":
            # The creator query builds a fresh tree. Only the Qt model populates
            # GetDefinitionGroupPath, so check the cached path independently.
            path = "InspectionHidden->GetDefinitionGroupPath()"
            assert ctl("eval", 'InspectionLoaded->GetDefinitionGroupPath() == "Probe Group"')["value"]
            assert ctl("eval", f"{path} == nil")["value"]
            core = probes / "InspectionHidden.ocd" / "DefCore.txt"
            core.write_text(core.read_text(encoding="utf-8").replace("HideInCreator=true", "HideInCreator=false"),
                            encoding="utf-8")
            ctl("reload", "InspectionHidden", "--kind", "def")
            assert ctl("eval", f'{path} == "Probe Group"')["value"]
            loaded.parent.rename(probes / "Renamed.ocd")
            assert not ctl("reload", "InspectionLoaded", "--kind", "def", expected=1)["ok"]
            assert not ctl("defs", "--all", "InspectionLoaded")["total"]
            assert ctl("eval", f'{path} == "Probe Group"')["value"]
            ctl("step", "3")
            return
        assert ctl("script-info", "InspectionLoaded", "--callback", "BeforeReload")["implementations"]
        loaded.write_text("""
            func AfterReload() {}
            local removal_probe;
            func OnSynchronized()
            {
                if (!removal_probe) return;
                removal_probe.mask = GBackSolid(-3, -2);
                RemoveObject();
            }
            func Destruction()
            {
                if (!removal_probe) return;
                if (++removal_probe.calls == 1) RemoveObject();
            }
            func FxLifetimeStop(object target, proplist effect, int reason, bool temp) { return FX_OK; }
        """, encoding="utf-8")
        ctl("reload", "InspectionLoaded", "--kind", "def")
        assert not ctl("script-info", "InspectionLoaded", "--callback", "BeforeReload")["implementations"]
        assert ctl("script-info", "InspectionLoaded", "--callback", "AfterReload")["implementations"]
        assert "Clonk" in ctl("script-info", "Clonk_Generic")["dependents"]
        info = ctl("script-info", "Clonk", "--callback", "CheckStuck")
        assert any(s["role"] == "include" and s["path"] == info["implementations"][0]["path"]
                   for s in info["sources"])
        rock = ctl("script-info", "Rock", "--callback", "Hit")
        assert [s["role"] for s in rock["sources"]] == ["self", "append"], rock
        active, inherited = rock["implementations"]
        assert active["path"].endswith("Probe.c") and active["line"] == 2, active
        assert inherited["path"] == rock["sources"][0]["path"] and inherited["line"] > 0
        assert not ctl("script-info", "Rock", "--callback", "MissingHook")["implementations"]
        assert not ctl("check-actions", "UnknownProbeDef", expected=1)["ok"]
        report = ctl("check-actions", expected=1)
        assert report["missing"] == [
            {"definition": "Rock", "action": action, "property": prop, "callback": "MissingHook"}
            for action, prop in [("Probe", "PhaseCall"), ("Transition", "StartCall"),
                                 ("Transition", "EndCall"), ("Transition", "AbortCall")]
        ], report
        assert ctl("check-actions", "Rock", expected=1)["checked"] == 5
        config.write_text(settings, encoding="utf-8")
        probe.write_text(PROBE.replace("MissingHook", "Hit"), encoding="utf-8")
        ctl("reload", "--kind", "scenario", "--paused")
        assert ctl("script-info", "InspectionSkipped", "--callback", "BeforeReload")["implementations"]
        assert ctl("script-info", "InspectionLoaded", "--callback", "AfterReload")["implementations"]
        visible = ctl("defs", "--creator", "Inspection", "--limit", "1")
        assert visible["total"] == 2 and len(visible["defs"]) == 1, visible
        # A later predicate or sort callback can invalidate a previous match,
        # or a match whose sort key has not yet been evaluated.
        for query in (
            'FindObject(in_pair, Find_Func("RemoveEarlierMatch", []), Sort_Func("EqualSearchKey"))',
            'FindObject(in_pair, Sort_Func("RemoveOtherMatch", pair))',
            'FindObjects(in_pair, Find_Func("RemoveEarlierMatch", []))',
            'FindObjects(in_pair, Sort_Multiple(Sort_Func("RemoveOtherMatch", pair), Sort_Mass()))',
        ):
            code = """
                var pair = [CreateObject(Rock, 50, 50), CreateObject(Rock, 60, 50)];
                var in_pair = Find_InArray(pair);
                var result = QUERY;
                var live = FindObjects(in_pair);
                if (GetLength(live) != 1) return false;
                if (GetType(result) == C4V_Array)
                    return GetLength(result) == 1 && result[0] == live[0];
                return result == live[0];
            """.replace("QUERY", query)
            assert ctl("eval", code)["value"], query
        # The runner-up still outranks the third match after the leader dies.
        for query in (
            'FindObject(criteria, Sort_Func("VisitRank", seen)) == seen[1]',
            'FindObjects(criteria, Sort_Func("VisitRank", seen))[0] == seen[1]',
            'ObjectCount(criteria) == 2',
        ):
            code = """
                var trio = [CreateObject(Rock, 10, 10), CreateObject(Rock, 20, 20), CreateObject(Rock, 30, 30)];
                var seen = [], criteria = Find_And(Find_InArray(trio), Find_Func("RemoveLeader", seen));
                return (QUERY) && GetLength(seen) == 3;
            """.replace("QUERY", query)
            assert ctl("eval", code)["value"], query
        # An always-true fallback still has to evaluate the first alternative.
        count_query = """
            var seen = [], pair = [CreateObject(Rock, 10, 10), CreateObject(Rock, 20, 20)];
            var either = Find_Or(Find_Func("RemoveEarlierMatch", seen), Find_Not(Find_InArray([])));
            return ObjectCount(Find_InArray(pair), either) == 1;
        """
        assert ctl("eval", count_query)["value"]
        # Two matches in one sector, then a different sector removes its winner.
        sector_query = """
            var trio = [CreateObject(Rock, 10, 10), CreateObject(Rock, 20, 10), CreateObject(Rock, 80, 10)];
            var match = FindObject(Find_InRect(0, 0, 100, 40), Find_InArray(trio),
                                   Sort_Func("RemoveSectorLeader", trio));
            return !trio[0] && match == trio[1];
        """
        assert ctl("eval", " ".join(sector_query.split()))["value"]
        # Missing definitions must leave existing landscape collision masks intact.
        mask = """
            ClearFreeRect(70, 70, 60, 60);
            if (GBackSolid(97, 98)) return false;
            CreateObject(MovingBrick, 100, 100);
            return GBackSolid(97, 98);
        """
        assert ctl("eval", mask)["value"]
        assert not ctl("reload", "MissingInspectionDef", "--kind", "def", expected=1)["ok"]
        assert ctl("eval", "GBackSolid(97, 98)")["value"], "failed reload removed a live mask"
        # A live mesh must keep its material when its definition is replaced in place.
        number = ctl("eval", "CreateObject(Lorry, 100, 100)->ObjectNumber()")["value"]
        material_query = f"Object({number})->GetMeshMaterial(0)"
        # Both ends share the skeleton being replaced. The second attachment
        # must detach safely when its definition fails to reload below.
        for child in ("Lorry", "InspectionLoaded"):
            assert ctl("eval", f'Object({number})->AttachMesh({child}, "Main", "Main")')["value"]
        # Check the initial scenario reload too. Reusing an old material address
        # could silently swap Lorry and Lorry_Damaged on any reload.
        for attempt in range(6):
            if attempt:
                ctl("reload", "Lorry", "--kind", "def")
            material = ctl("eval", material_query)["value"]
            assert material == "Lorry", (attempt, material)
        # Inactive objects retain mesh instances, including across successive reloads.
        assert ctl("eval", f"Object({number})->SetObjectStatus(C4OS_INACTIVE, false)")["value"]
        for _ in range(2):
            ctl("reload", "Lorry", "--kind", "def")
        assert ctl("eval", f"Object({number})->SetObjectStatus(C4OS_NORMAL)")["value"]
        assert ctl("eval", material_query)["value"] == "Lorry"
        variant = """
            var obj = CreateObject(InspectionLoaded, 60, 60);
            return obj->SetGraphics("Variant") && obj->GetMeshMaterial(0) == "Lorry";
        """
        assert ctl("eval", " ".join(variant.split()))["value"]
        # A target window survives passive deactivation. Clearing references or
        # removing the target closes only that window, before the next frame.
        lifecycle = """
            var target = CreateObject(Rock, 100, 100);
            var menu = GuiOpen({Target = target, Symbol = target});
            var other = GuiOpen({Symbol = target});
            if (!menu || !other) return false;
            target->Message("Removal probe");
            target->SetLightRange(20, 10);
            if (!target->CreateParticle("Smoke", 0, 0, 0, 0, 20, {Attach = ATTACH_Front}, 1)) return false;
            if (!target->CreateParticle("Smoke", 0, 0, 0, 0, 20, {Attach = ATTACH_Back}, 1)) return false;
            target->SetObjectStatus(C4OS_INACTIVE, false);
            if (!GuiUpdate({Text = "Retained"}, menu)) return false;
            target->SetObjectStatus(C4OS_NORMAL);
            target->SetObjectStatus(C4OS_INACTIVE, true);
            if (GuiClose(menu)) return false;
            target->SetObjectStatus(C4OS_NORMAL);
            menu = GuiOpen({Target = target});
            if (!menu) return false;
            target->Message("Reactivated");
            if (!target->CreateParticle("Smoke", 0, 0, 0, 0, 20, {Attach = ATTACH_Back}, 1)) return false;
            target->RemoveObject();
            return !GuiClose(menu) && GuiClose(other);
        """
        result = ctl("eval", " ".join(lifecycle.split()))
        assert result["value"] is True, result
        clean = ctl("check-actions")
        assert clean["checked"] == report["checked"] and not clean["missing"], clean
        if mode == "hidden":
            assert ctl("eval", 'CreateParticle("Smoke", 50, 50, 0, 0, 100, {ForceX=PV_Wind(50)}, 500)')["value"]
            ctl("step", "5")
        # Exercise removal after a real load failure, not just an unknown ID.
        assert ctl("eval", "ProbeDefinition() == InspectionLoaded")["value"]
        assert ctl("script-info", "InspectionHidden", "--callback", "AfterReload")["implementations"]
        ctl("eval", "ClearFreeRect(0, 0, 130, 40)")
        setup = """
            var obj = CreateObject(InspectionLoaded, POS, 20);
            if (!AddEffect("Lifetime", obj, 1, 0, obj)) return nil;
            return obj->ObjectNumber();
        """
        # Activation restores the mask before OnSynchronized. Removing the
        # object there must tolerate a second removal request in Destruction.
        reentry = """
            var obj = CreateObject(InspectionLoaded, 30, 20);
            var state = {calls = 0};
            obj.removal_probe = state;
            obj->SetObjectStatus(C4OS_INACTIVE, false);
            if (GBackSolid(27, 18)) return false;
            obj->SetObjectStatus(C4OS_NORMAL);
            return !obj && state.mask && state.calls == 1 && !GBackSolid(27, 18);
        """
        result = ctl("eval", " ".join(reentry.split()))
        assert result["value"] is True, result
        active = ctl("eval", setup.replace("POS", "30"))["value"]
        number = ctl("eval", setup.replace("POS", "90"))["value"]
        assert active and number
        assert ctl("eval", f"Object({number})->SetObjectStatus(C4OS_INACTIVE, false)")["value"]
        assert ctl("eval", "GBackSolid(27, 18) && !GBackSolid(87, 18)")["value"]
        ctl("reload", "InspectionLoaded", "--kind", "def")
        assert ctl("eval", "GBackSolid(27, 18) && !GBackSolid(87, 18)")["value"]
        loaded.parent.rename(probes / "Renamed.ocd")
        assert not ctl("reload", "InspectionLoaded", "--kind", "def", expected=1)["ok"]
        assert not ctl("defs", "--all", "InspectionLoaded")["total"]
        assert not ctl("script-info", "InspectionHidden", "--callback", "AfterReload")["implementations"]
        assert ctl("eval", "!GBackSolid(27, 18) && !GBackSolid(87, 18) && GBackSolid(97, 98)")["value"]
        assert ctl("eval", f"!Object({number}) && !Object({active}) && !ProbeDefinition()")["value"]
        if mode == "hidden":
            # Synchronization queued a reset before each reload. A captured
            # function would still call the previous HUD's Construction.
            check_reset = """
                var hud = FindObject(Find_ID(GUI_Controller));
                if (!hud) return false;
                var found = false;
                for (var i = 0; i < GetEffectCount("IntScheduleCall", hud); ++i)
                {
                    var fn = GetEffect("IntScheduleCall", hud, i).Function;
                    if (fn == "Reset") found = true;
                    if (GetType(fn) == C4V_Function && GetFunctionName(fn) == "Reset") return false;
                }
                return found;
            """
            assert ctl("eval", check_reset)["value"], "HUD reset must resolve the current script"
        ctl("step", "3")
    finally:
        try:
            if proc.poll() is None:
                reply = oc_ctl.send_command(started["socket"], {"cmd": "quit"}, timeout=10 * TIMEOUT_SCALE)
                assert reply.get("quitting"), reply
            code = proc.wait(timeout=15 * TIMEOUT_SCALE)
            if code != 2:  # C4XRV_Aborted, intentional quit before game over
                tail = Path(started["log"]).read_text(encoding="utf-8", errors="replace")[-2000:]
                raise RuntimeError(f"Unexpected engine exit {code} during inspection.\n{tail}")
        finally:
            if proc.poll() is None:
                proc.kill()
                proc.wait()
            proc.stdin.close()
    print(f"Script inspection, object cleanup and shutdown passed with {clean['checked']} linked action callbacks after reload.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build", type=Path)
    parser.add_argument("--mode", choices=("headless", "hidden", "editor"), default="headless")
    args = parser.parse_args()
    directory = tempfile.TemporaryDirectory(prefix="oc-inspect-")
    try:
        run(args.build.resolve(), Path(directory.name), args.mode)
    finally:
        keep_log(Path(directory.name, "session", "engine.log"), f"inspection-{args.mode}")
        # Windows can briefly retain file handles after the graphical client exits.
        deadline = time.monotonic() + 5
        while True:
            try:
                directory.cleanup()
                break
            except PermissionError:
                if time.monotonic() >= deadline:
                    raise
                time.sleep(0.1)
