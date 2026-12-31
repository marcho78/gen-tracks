"""Exercise the installed command protocol without a display, network or GPU."""
from __future__ import annotations

import json
import os
from pathlib import Path
import shutil
import sqlite3
import subprocess
import sys
import time
from tempfile import TemporaryDirectory
import unittest

APP = Path(sys.argv.pop(1)).resolve()


class DesktopCommands(unittest.TestCase):
    def setUp(self):
        workspace = TemporaryDirectory()
        self.addCleanup(workspace.cleanup)
        self.root = Path(workspace.name)
        self.models = self.root / "Models"
        self.models.mkdir()
        self.env = dict(os.environ, HOME=str(self.root),
                        XDG_CACHE_HOME=str(self.root / "cache"),
                        GEN_TRACKS_HOME=str(self.root / "library"),
                        GEN_TRACKS_MODELS=str(self.models),
                        HF_HUB_CACHE=str(self.root / "hub"),
                        GEN_TRACKS_AUDIO=str(self.root / "music"))
        for key in ("WAYLAND_DISPLAY", "DISPLAY", "QT_QPA_PLATFORM", "TORCH_HOME", "GEN_TRACKS_DEMUCS",
                    "GEN_TRACKS_DEMUCS_PYTHON", "GEN_TRACKS_BACKEND", "GEN_TRACKS_GPU"):
            self.env.pop(key, None)

    def command(self, *arguments, fails=False):
        result = subprocess.run([APP, *map(str, arguments), "--json"], capture_output=True,
                                env=self.env, text=True, timeout=20)
        self.assertEqual(result.returncode, int(fails), result.stderr)
        if fails:
            self.assertFalse(result.stdout)
            return json.loads(result.stderr.splitlines()[-1])["error"]
        return json.loads(result.stdout)

    @unittest.skipIf(os.geteuid() == 0 or os.uname().machine != "x86_64", "managed installs are per user on x86_64")
    def test_update_channel_is_a_per_installation_setting(self):
        target = self.root / ".local/bin/gen-tracks"
        target.parent.mkdir(parents=True)
        shutil.copyfile(APP, target)
        target.chmod(0o755)
        for key in ("OMARCHY_LOOK_SCREENSHOT", "GEN_TRACKS_NO_UPDATES"):
            self.env.pop(key, None)

        def update(*args):
            return json.loads(subprocess.check_output([target, "--json", "update", *args],
                                                      env=self.env, timeout=10))

        status = update("status")
        self.assertTrue(status["managed"])
        self.assertEqual(status["channel"], "stable")
        update("disable")
        self.assertEqual(update("channel", "beta")["channel"], "beta")
        self.env["GEN_TRACKS_HOME"] = str(self.root / "other-library")
        opted = update("status")
        self.assertFalse(opted["automatic"])
        self.assertEqual(opted["channel"], "beta")
        self.assertEqual(status["installedChannel"], opted["installedChannel"])
        self.assertEqual(status["installedTag"], opted["installedTag"])
        display = status["version"]
        if status["installedChannel"] == "beta":
            display = status["installedTag"][1:]
            self.assertEqual(display, f'{status["version"]}-beta.{status["build"]}+g{status["commit"][:7]}')
        reported = subprocess.check_output([target, "--version"], text=True, env=self.env)
        self.assertEqual(reported.strip(), f"gen-tracks {display}")
        self.assertEqual(update("channel", "stable")["channel"], "stable")
        self.assertFalse((self.root / "other-library").exists())
        self.env["GEN_TRACKS_NO_UPDATES"] = "1"
        self.assertFalse(update("status")["managed"])
        self.assertIn("user installation", self.command("update", "channel", "beta", fails=True))

    def recording(self, name="a café.flac", seconds=2):
        path = self.root / name
        subprocess.run(["ffmpeg", "-nostdin", "-loglevel", "error", "-f", "lavfi",
                        "-i", "sine=frequency=320:sample_rate=48000", "-t", str(seconds),
                        "-ac", "2", "-metadata", "genre=Ambient", path], check=True)
        return path

    def test_idle_model_memory_is_independent_of_device_usage(self):
        # Exercise a machine without an NVIDIA utility or a running model.
        self.env["PATH"] = str(self.root)
        stats = self.command("resources")
        self.assertIsNone(stats["gpu"])
        self.assertGreater(stats["available"], 0)
        self.assertEqual(stats["workers"], [])

    def test_resources_distinguish_driver_reservations_from_free_memory(self):
        tool = self.root / "nvidia-smi"
        tool.write_text(
            "#!/bin/sh\n"
            'test "$1" = "--id=0" || exit 1\n'
            'test "$2" = "--query-gpu=name,memory.used,memory.total,memory.free,utilization.gpu,temperature.gpu" || exit 1\n'
            'echo "Test, GPU, 7846, 8192, 17, 100, 62"\n'
        )
        tool.chmod(0o700)
        self.env["PATH"] = str(self.root) + os.pathsep + self.env["PATH"]
        stats = self.command("resources")
        self.assertEqual(stats["gpu"], {"name": "Test, GPU", "used": 7846, "total": 8192,
                                        "free": 17, "utilization": 100, "temperature": 62})
        self.assertEqual(stats["workers"], [])

    def test_local_writers_are_discoverable_without_loading_or_downloading(self):
        expected = {"gemma-4-e4b", "qwen3-4b", "qwen2.5-vl-7b", "llama-3.2-3b", "neutrino-2"}
        catalog = self.command("podcast", "writers")
        self.assertEqual({entry["id"] for entry in catalog}, expected)
        self.assertEqual(self.command("podcast", "voices")["localWriters"], catalog)
        self.assertFalse(any(entry["ready"] for entry in catalog))
        self.assertTrue(all(entry["downloadBytes"] >= entry["bytes"] > 0 for entry in catalog))
        for entry in catalog:
            self.assertIn(16384, entry["contexts"])
            self.assertIn(32768, entry["contexts"])
            self.assertEqual(65536 in entry["contexts"], entry["id"] == "neutrino-2")
        plan = self.root / "brief.json"
        request = dict(topic="Morning show", writer="managed", model="gemma-4-e4b", writerContext=16384)
        plan.write_text(json.dumps(request))
        self.assertIn("Set up Gemma", self.command("podcast", "write", plan, fails=True))
        for size in (1, 65536, 131072):
            plan.write_text(json.dumps(dict(request, writerContext=size, lookup="newsapi")))
            self.assertIn("context size", self.command("podcast", "write", plan, fails=True))
        request["endpoint"] = "http://127.0.0.1:8000"
        plan.write_text(json.dumps(request))
        self.assertIn("Clear the server", self.command("podcast", "write", plan, fails=True))
        for model in ("../wrong", "kokoro", "qwen", "flash", "http://127.0.0.1:3000"):
            plan.write_text(json.dumps(dict(request, model=model)))
            self.assertIn("Choose a local model", self.command("podcast", "write", plan, fails=True))
            self.assertIn("Choose a local model", self.command("podcast", "install-writer", model, fails=True))
        self.assertFalse((self.models / "Gen-Tracks/writers").exists())
        self.assertEqual(self.command("resources")["workers"], [])

    def test_mix_an_existing_playlist_locally(self):
        paths = [self.recording(f"track{i}.flac", seconds=24) for i in range(3)]
        before = [p.read_bytes() for p in paths]
        ids = self.command("import", *paths)["ids"][::-1]
        dest = self.command("playlist", "create", "Afternoon", *ids)["id"]
        plan = self.command("mix-playlist", dest, "--plan")
        self.assertEqual(plan["seconds"], 56)
        self.assertEqual(plan["tracks"], ids)
        self.assertIn("enough audio", self.command("mix-playlist", dest, "--minutes", 2, fails=True))
        self.assertIn("crossfade", self.command("mix-playlist", dest, "--crossfade", 33, fails=True))
        self.assertEqual(self.command("queue")["jobs"], [])
        first = self.command("mix-playlist", dest, "--minutes", 1)
        self.assertEqual(first["duration"], 60)
        self.assertEqual([c["track"] for c in first["cues"]], ids)
        previous = Path(first["file"]).read_bytes()
        second = self.command("mix-playlist", dest)
        self.assertEqual(second["duration"], plan["seconds"])
        self.assertNotEqual(first["file"], second["file"])
        self.assertEqual(Path(first["file"]).read_bytes(), previous)
        self.assertEqual([p.read_bytes() for p in paths], before)
        self.assertEqual(self.command("cloud", "usage")["models"], [])
        lists = self.command("playlists")
        self.assertEqual(len(lists), 1)
        self.assertEqual(lists[0]["members"], ids)
        self.assertEqual(lists[0]["mix"], second["mix"])
        self.command("pause")
        more = self.command("dj-set", "60 minutes of dub", "--playlist", dest, "--model",
                            "ace-hermes", "--allow-cloud", "--enqueue")
        self.assertEqual(more["playlist"], dest)
        self.assertEqual(self.command("playlists"), lists)

    def test_podcast_drafts_and_media_classification(self):
        plan = self.root / "episode.json"
        data = {"title": "Opening", "hosts": [{"name": "Alex"}, {"name": "Sam"}],
                "content": "Alex: One.\nSam: [ID] This is our station.", "writer": "codex"}
        plan.write_text(json.dumps(data))
        result = self.command("podcast", "script", plan)
        self.assertEqual([s["host"] for s in result["segments"]], [1, 2])
        self.assertEqual(result["segments"][1]["kind"], "station")
        self.assertIn("Confirm", self.command("podcast", "write", plan, fails=True))
        self.assertIn("Confirm", self.command("podcast", "sources", plan, fails=True))
        self.assertEqual(self.command("podcast", "list"), [])
        self.assertFalse(any(e["ready"] for e in self.command("podcast", "voices")["engines"]))
        data["endpoint"] = "http://localhost:8000?key=private"
        plan.write_text(json.dumps(data))
        self.assertIn("local HTTP", self.command("podcast", "script", plan, fails=True))
        ids = self.command("import", self.recording("bed.flac", 4), self.recording("speech.flac", 1))["ids"]
        ids.sort(key=lambda track: self.command("show",track)["duration"], reverse=True)
        self.command("edit", ids[1], "--fields", '{"kind":"speech"}')
        self.assertEqual(self.command("show", ids[1])["meta"]["kind"], "speech")
        data.pop("endpoint")
        data["segments"] = [{"kind": "music", "track": ids[0]},
                            {"kind": "recording", "track": ids[1], "placement": "outro"}]
        plan.write_text(json.dumps(data))
        episode = self.command("podcast", "render", plan)
        self.assertEqual(self.command("podcast", "list")[0]["id"], episode["master"])
        self.assertEqual(self.command("show", episode["master"])["meta"]["kind"], "show")
        self.assertEqual(self.command("podcast", "show", episode["master"])["timeline"][1]["start"], 3)
        self.assertTrue(Path(episode["path"]).is_file())

    def test_dj_set_preview_and_consent(self):
        prompt = "90 minutes of deep house. Intro: wind. Mid: percussion. Ending: piano."
        fixed = self.command("dj-set", prompt, "--model", "flash", "--plan", "--seed", 0, "--same-seed")
        self.assertTrue(all(p["recipe"]["seed"] == 0 for p in fixed["parts"]))
        for model in ("flash", "turbo", "sft", "xl-turbo", "xl-sft", "minimax", "minimax-gguf", "gguf-turbo", "gguf-sft", "gguf-xl-sft", "sa3-medium", "sa3-small"):
            plan = self.command("dj-set", prompt, "--model", model, "--plan", "--seed", 10)
            self.assertEqual(plan["seconds"], 5400)
            self.assertEqual(plan["source_seconds"], 5688)
            self.assertEqual(len(plan["parts"]), 19)
            self.assertIn("wind", plan["parts"][0]["recipe"]["prompt"])
            self.assertIn("percussion", plan["parts"][8]["recipe"]["prompt"])
            self.assertIn("piano", plan["parts"][-1]["recipe"]["prompt"])
            self.assertEqual([p["recipe"]["seed"] for p in plan["parts"]], list(range(10, 29)))
        ideas = self.root / "edits.json"
        ideas.write_text('[{"title":"Low tides","arrangement":"tuned drums"}]')
        custom = self.command("dj-set", prompt, "--minutes", 60, "--plan", "--ideas", ideas)
        self.assertEqual(custom["parts"][0]["recipe"]["title"], "Low tides")
        self.assertEqual(len(custom["parts"]), 13)
        self.assertIn("tuned drums", custom["parts"][0]["recipe"]["prompt"])
        plan["parts"][0]["recipe"]["title"] = "Under the boardwalk"
        plan["parts"][0]["arrangement"] = "Solo piano over muted percussion"
        plan["parts"][0]["recipe"]["model"] = "ace-cloud"
        ideas.write_text(json.dumps(plan))
        reviewed = self.command("dj-set", prompt, "--model", "turbo", "--plan", "--ideas", ideas)
        self.assertEqual(reviewed["parts"][0]["recipe"]["title"], "Under the boardwalk")
        self.assertIn("Solo piano over muted percussion", reviewed["parts"][0]["recipe"]["prompt"])
        self.assertTrue(all(p["recipe"]["model"]=="turbo" for p in reviewed["parts"]))
        self.assertEqual(reviewed["seconds"], 5400)
        for flags in (("--model", "ace-cloud"), ("--plan", "--openrouter", "openrouter/free")):
            self.assertIn("--allow-cloud", self.command("dj-set", prompt, *flags, fails=True))
        self.assertEqual(self.command("playlists"), [])
        self.assertEqual(self.command("queue")["jobs"], [])
        self.assertEqual(self.command("cloud", "usage")["models"], [])
        self.command("pause")
        queued = self.command("dj-set", prompt, "--model", "ace-hermes", "--allow-cloud", "--enqueue")
        self.assertEqual(len(queued["queued"]),20)
        self.assertEqual(queued["mix_job"],queued["queued"][-1])
        self.assertEqual(self.command("playlists")[0]["members"],[])
        jobs = self.command("queue")["jobs"]
        self.assertEqual(jobs[-1]["recipe"]["model"],"dj-mix")
        self.assertEqual(jobs[-1]["recipe"]["seconds"],5400)
        self.assertTrue(all(j["playlist"]==queued["playlist"] for j in jobs[:-1]))
        self.assertIsNone(jobs[-1]["playlist"])

    def test_short_set_keeps_the_originals_and_requires_new_consent(self):
        # Stand in for short cloud results. Only the local mixer may run.
        self.command("pause")
        batch = self.command("dj-set", "two minutes of dub", "--title", "Bridges",
                             "--model", "ace-hermes", "--allow-cloud", "--enqueue")
        master = batch["mix_job"]
        ids = [self.command("import", self.recording(f"{n}.flac", seconds))["ids"][0]
               for n, seconds in enumerate([30, 30, 30, 69])]
        database = self.root / "library/library.sqlite3"
        def deliver(job,track):
            with sqlite3.connect(database) as db:
                db.execute("UPDATE jobs SET state='complete',track=? WHERE id=?", (track,job))
                db.execute("INSERT INTO members SELECT playlist,track,number FROM jobs WHERE id=?", (job,))
        for i,job in enumerate(batch["queued"][:-1]):
            deliver(job,ids[i])
        result = self.command("resume")
        failed = next(j for j in result["jobs"] if j["id"] == master)
        self.assertEqual(failed["stage"],"shortSet")
        self.assertEqual(failed["extra"],{"count":1,"model":"ace-hermes","seconds":69})
        self.assertEqual(self.command("finish-dj-set",master),failed["extra"])
        self.assertIn("--allow-cloud",self.command("finish-dj-set",master,"--tracks",1,fails=True))
        self.command("finish-dj-set",master,"--tracks",2,"--allow-cloud",fails=True)
        self.assertEqual(len(self.command("queue")["jobs"]),4)
        self.command("pause")
        extra = self.command("finish-dj-set",master,"--tracks",1,"--allow-cloud")["queued"]
        self.assertEqual(len(extra),1)
        self.command("finish-dj-set",master,"--tracks",1,"--allow-cloud",fails=True)
        with sqlite3.connect(database) as db:
            self.assertEqual(db.execute("SELECT count(*) FROM cloud_requests").fetchone()[0],4)
        deliver(extra[0],ids[3])
        result = self.command("resume")
        self.assertTrue(all(j["state"]=="complete" for j in result["jobs"]))
        playlist = self.command("playlists")[0]
        self.assertEqual(playlist["members"],[ids[0],ids[1],ids[3],ids[2]])
        mix = self.command("show",playlist["mix"])
        self.assertEqual(mix["duration"],120)
        self.assertEqual([c["track"] for c in mix["dj"]["cues"]],playlist["members"])
        dest = self.root / "Set"
        self.command("export-dj-set",playlist["mix"],dest)
        self.assertEqual(len(list((dest / "Tracks").glob("*.flac"))),4)
        self.assertTrue((dest / "Mix.flac").is_file())
        self.assertEqual(self.command("cloud","usage")["models"],[])

    def test_cloud_access_is_explicit(self):
        data = self.command("check")["status"]
        catalog = {m["id"]: m for m in data["cloud"]}
        self.assertEqual({m["provider"] for m in catalog.values()}, {"ace", "lyria", "elevenlabs", "hermes"})
        self.assertEqual([m["id"] for m in catalog.values() if m["reference"]], ["lyria-4"])
        for model in catalog:
            error = self.command("generate", "Quiet morning", "--model", model, "--enqueue", fails=True)
            self.assertIn("--allow-cloud", error)
        source = self.recording(seconds=4)
        error = self.command("generate", "Quiet morning", "--model", "lyria-4", "--reference", source,
                             "--allow-cloud", "--enqueue", fails=True)
        self.assertIn("--allow-reference-upload", error)
        error = self.command("generate", "Quiet morning", "--model", "lyria-4", "--seconds", 30,
                             "--allow-cloud", "--enqueue", fails=True)
        self.assertIn("45", error)
        error = self.command("generate", "Quiet morning", "--model", "elevenlabs", "--seed", 52,
                             "--allow-cloud", "--enqueue", fails=True)
        self.assertIn("seed", error)
        self.assertEqual(self.command("queue")["jobs"], [])
        self.assertEqual(self.command("cloud", "usage", "--days", 0), {"models": [], "since": 0})

    def test_cloud_recovery_never_submits_from_the_cli(self):
        # Keep the isolated queue paused. No connection to Hermes is made.
        self.command("pause")
        jobs = self.command("generate", "Warm flutes", "--model", "ace-hermes", "--count", 2,
                            "--allow-cloud", "--enqueue")["queued"]
        self.assertEqual(len(jobs), 2)
        first, second = jobs
        for job in jobs:
            self.assertEqual(self.command("cancel", job)["state"], "canceled")
        self.assertIn("--allow-cloud", self.command("retry", first, fails=True))
        self.assertIn("No saved cloud result", self.command(
            "retry", first, "--allow-cloud", "--recover-only", fails=True))
        marker = "synthetic_id_for_recovery"
        with sqlite3.connect(self.root / "library/library.sqlite3") as database:
            database.execute("UPDATE cloud_requests SET remote=? WHERE job=?",
                             (json.dumps([marker]), first))
        snapshot = self.command("queue")
        self.assertNotIn(marker, json.dumps(snapshot))
        self.assertTrue(snapshot["paused"])
        self.assertEqual([j["id"] for j in snapshot["jobs"] if j["can_recover"]], [first])
        self.assertEqual(self.command("retry", first, "--allow-cloud", "--recover-only")["state"], "queued")
        self.assertEqual(self.command("retry", second, "--allow-cloud")["state"], "queued")
        self.assertEqual(self.command("cloud", "usage")["models"], [])

    def test_unavailable_local_assistant_preserves_track(self):
        row = self.command("import",self.recording())["ids"][0]
        before = self.command("show",row)
        self.assertIn("5Hz",self.command("assist","quiet rain",fails=True))
        self.assertIn("5Hz",self.command("suggest-tags",row,fails=True))
        self.assertEqual(self.command("show",row),before)

    def test_no_missing_or_wrong_stem_model_is_downloaded(self):
        song = self.recording()
        row = self.command("import",song)["ids"][0]
        self.env["GEN_TRACKS_DEMUCS"] = str(self.root / "missing.pt")
        self.assertFalse(self.command("check")["status"]["stems"]["ready"])
        self.assertIn("Demucs", self.command("stems",row,fails=True))
        self.assertIn("two or four",self.command("stems",row,"--count",3,fails=True))
        self.assertEqual(len(self.command("list")),1)
        self.assertFalse((self.root/"missing.pt").exists())

    def test_stem_model_cache_and_integrity_are_independent_of_ace_step(self):
        self.env.pop("GEN_TRACKS_MODELS")
        self.env["GEN_TRACKS_DEMUCS_PYTHON"] = sys.executable
        def status():
            return self.command("models", "list", "--kind", "stems")[0]

        model = status()
        path = self.root / "cache/gen-tracks/models/htdemucs/hdemucs_high_trained.pt"
        self.assertEqual(Path(model["path"]), path)
        self.assertTrue(model["managed"] and model["runtimeReady"] and model["cpuOnly"])
        self.assertFalse(model["ready"])
        self.assertEqual(model["downloadBytes"], 334697255)
        self.assertFalse(path.parent.exists())

        external = self.root / "external.pt"
        external.write_bytes(b"wrong checkpoint")
        self.env["GEN_TRACKS_DEMUCS"] = str(external)
        self.assertFalse(status()["managed"])
        self.assertIn("checkpoint", self.command("models", "install", "htdemucs", fails=True))
        self.assertEqual(external.read_bytes(), b"wrong checkpoint")
        self.assertFalse(path.parent.exists())
        self.env.pop("GEN_TRACKS_DEMUCS")

        path.parent.mkdir(parents=True)
        (path.parent / ".gen-tracks").write_text("gen-tracks-v1\n")
        part = path.with_suffix(".pt.part")
        part.write_bytes(b"partial")
        self.assertEqual(status()["downloadBytes"], model["downloadBytes"] - part.stat().st_size)
        part.rename(path)
        # A full-sized replacement can fool discovery but must never reach torch.load.
        with path.open("r+b") as output:
            output.truncate(model["weightBytes"])
        stamp = path.parent / ".ready-htdemucs-v1"
        stamp.write_text("htdemucs")
        self.assertTrue(status()["ready"])
        row = self.command("import", self.recording())["ids"][0]
        self.assertIn("SHA-256", self.command("stems", row, fails=True))
        self.assertFalse(status()["ready"])
        self.assertTrue(status()["repair"])
        self.assertEqual(len(self.command("list")), 1)
        self.env["GEN_TRACKS_DEMUCS_PYTHON"] = str(self.root / "missing")
        self.assertFalse(status()["runtimeReady"])
        self.assertIn("runtime", self.command("models", "install", "htdemucs", fails=True))

    def test_terms_across_metadata_and_timed_lyrics(self):
        song = self.recording(seconds=8)
        track = self.command("import", song)["ids"][0]
        timing = self.root / "words.lrc"
        timing.write_text("[00:00.120]Marigold\n[00:04.220]Apricot\n", encoding="utf-8")
        self.command("edit", track, "--title", "Quiet", "--lrc", timing,
                     "--fields", '{"bpm":86,"artist":"Copper"}')
        text = "MARIGOLD 86 copper apricot"
        self.assertEqual([t["id"] for t in self.command("list", text)], [track])
        for name in ("One", "Two"):
            rules = {"model": "import", "text": text}
            result = self.command("playlist", "smart", name, "--rules", json.dumps(rules))
            self.assertEqual(result["members"], [track])
        self.command("edit", track, "--clear-lrc")
        self.assertEqual(self.command("list", text), [])
        self.assertEqual([p["members"] for p in self.command("playlists")], [[], []])

    def test_timed_lyrics_are_separate_and_reversible(self):
        song = self.recording(seconds=8)
        initial = song.read_bytes()
        index = self.command("import",song)["ids"][0]
        words = self.root / "words.lrc"
        destination = self.root / "out.lrc"
        words.write_text("[ar:Unrelated]\n[00:00.34]A\n[00:03.567]B\n",encoding="utf-8")
        self.command("edit",index,"--lrc",words)
        current = self.command("show",index)
        self.assertEqual(current["meta"]["cues"],[{"ms":340,"text":"A"},{"ms":3567,"text":"B"}])
        self.assertEqual(current["meta"]["artist"],"")
        self.assertEqual(current["recipe"]["lyrics"],"")
        self.command("edit",index,"--title","Updated")
        self.command("export",index,destination)
        self.assertEqual(destination.read_text(),"[00:00.340]A\n[00:03.567]B\n")
        self.command("export",index,destination,fails=True)
        words.write_text("[00:10.42]Too far")
        self.command("edit",index,"--lrc",words,fails=True)
        self.assertEqual(self.command("show",index)["meta"]["cues"],current["meta"]["cues"])
        self.command("edit",index,"--clear-lrc")
        self.command("export",index,self.root/"none.lrc",fails=True)
        self.assertNotIn("cues",self.command("show",index)["meta"])
        self.assertEqual(initial,song.read_bytes())

    def test_library_roundtrip(self):
        first, second = self.recording(), self.recording("another take.flac")
        original = first.read_bytes()
        self.assertEqual(self.command("import", first, second)["added"], 2)
        self.assertEqual(self.command("import", first)["added"], 0)
        a = self.command("list", "café")[0]["id"]
        b = self.command("list", "another")[0]["id"]
        self.assertEqual(self.command("show", a)["sample_rate"], 48000)
        self.command("edit", a, "--title", "New title", "--genre", "Downtempo",
                     "--fields", '{"artist":"Test","bpm":88,"tags":"draft","favorite":true}')
        self.assertEqual(self.command("list", "draft")[0]["genre"], "Downtempo")
        self.command("edit", a, "--fields", '{"path":"/invalid"}', fails=True)
        for fmt in ("flac", "mp3", "wav", "json"):
            dest = self.root / f"saved.{fmt}"
            self.command("export", a, dest)
            if fmt == "json":
                data = json.loads(dest.read_text())
                self.assertEqual(data["metadata"]["bpm"], 88)
                self.assertTrue(data["metadata"]["favorite"])
                self.assertIn("recipe", data)
            else:
                out = subprocess.check_output(["ffprobe", "-v", "error", "-show_entries",
                        "format_tags=title,artist,genre", "-of", "json", dest], text=True)
                tags = json.loads(out)["format"]["tags"]
                self.assertEqual(tags["title"], "New title")
                self.assertEqual(tags["artist"], "Test")
            self.command("export", a, dest, fails=True)
        self.command("export", a, first, fails=True)
        self.assertEqual(first.read_bytes(), original)

        p = self.command("playlist", "create", "First playlist", b)["id"]
        self.command("playlist", "rename", p, "Mix")
        self.command("playlist", "add", p, a, b)
        self.assertEqual(self.command("playlists")[0]["members"], [b, a])
        self.command("playlist", "move", p, a, b)
        saved = self.root / "mix.m3u8"
        self.command("export-playlist", p, saved)
        self.assertEqual(saved.read_text().splitlines()[2::2], [str(first), str(second)])
        self.command("playlist", "remove", p, b)
        self.assertEqual(self.command("playlists")[0]["members"], [a])
        self.command("playlist", "delete", p)
        self.assertEqual(self.command("playlists"), [])
        self.command("edit", a, "--fields", '{"trashed":true}')
        self.assertEqual([t["id"] for t in self.command("list")], [b])
        self.assertEqual(self.command("list", "--trash")[0]["id"], a)
        self.assertEqual(first.read_bytes(), original)

    def test_review_survives_metadata_edits_and_restoring(self):
        path = self.recording()
        before = path.read_bytes()
        row = self.command("import", path)["ids"][0]
        self.command("edit", row, "--rating", 4, "--review", "winner")
        self.command("edit", row, "--rating", 6, fails=True)
        self.command("edit", row, "--review", "unknown", fails=True)
        self.command("edit", row, "--genre", "Pop")
        self.assertEqual(self.command("show", row)["meta"]["review"], "winner")
        self.command("edit", row, "--review", "archive")
        self.assertEqual(self.command("list")[0]["rating"], 4)
        self.command("edit", row, "--review", "clear", "--rating", 0)
        meta = self.command("show", row)["meta"]
        self.assertEqual((meta["review"], meta["rating"]), ("", 0))
        self.assertEqual(path.read_bytes(), before)

    def test_smart_playlists_are_live_and_cannot_be_manually_modified(self):
        one, two = self.recording(), self.recording("two.flac")
        self.command("import", one, two)
        a, b = [self.command("list", term)[0]["id"] for term in ("café", "two")]
        self.assertEqual(len(self.command("list", "two")), 1)
        rules = dict(min_rating=4, genre="ambient", model="import", text="café warm",
                     review="shortlist", bpm_min=80, bpm_max=90, favorite=True, album="Autumn")
        saved = self.command("playlist", "smart", "Selections", "--rules", json.dumps(rules))
        self.assertEqual(saved["members"], [])
        ident = saved["id"]
        self.command("edit", a, "--fields", json.dumps(dict(album="Autumn", bpm=80, favorite=True,
                     tags="Warm, calm", review="shortlist", rating=4)))
        self.assertEqual(self.command("playlists")[0]["members"], [a])
        output = self.root / "smart.m3u8"
        self.command("export-playlist", ident, output)
        self.assertEqual(output.read_text().splitlines()[2::2], [str(one)])
        self.command("playlist", "add", ident, b, fails=True)
        self.command("playlist", "remove", ident, a, fails=True)
        self.command("edit", a, "--genre", "Rock")
        self.assertEqual(self.command("playlists")[0]["members"], [])
        self.command("playlist", "smart", "Fresh", "--rules", '{"bpm_max":1000}', "--id", ident, fails=True)
        self.command("playlist", "smart", "Fresh", "--rules", '{"bpm_max":99,"bpm_min":120}', fails=True)
        self.command("playlist", "smart", "Fresh", "--rules", '{"review":"unreviewed"}', "--id", ident)
        self.assertEqual(self.command("playlists")[0]["members"], [b])
        self.command("edit", b, "--review", "archive")
        self.assertEqual(self.command("playlists")[0]["members"], [])
        self.command("playlist", "delete", ident)
        self.assertEqual(self.command("playlists"), [])

    def test_export_many_preflights_and_does_not_overwrite(self):
        paths = self.recording(), self.recording("take2.flac")
        before = [p.read_bytes() for p in paths]
        a, b = self.command("import", *paths)["ids"]
        for row in a, b:
            self.command("edit", row, "--title", "Same/Name {bpm}", "--fields", '{"artist":"Day","bpm":77}')
        dest = self.root / "release"
        for invalid in ["../{title}", "{other}", "{unclosed", "{title}}"]:
            self.command("export-many", dest, a, b, "--pattern", invalid, fails=True)
            self.assertFalse(dest.exists())
        self.command("export-many", dest, a, 999, fails=True)
        self.command("export-many", dest, a, a, fails=True)
        self.assertFalse(dest.exists())
        self.command("export-many", dest, b, a, "--pattern", "{title}", "--format", "flac")
        self.assertEqual({p.name for p in dest.iterdir()}, {"Same_Name {bpm}.flac", "Same_Name {bpm} (2).flac"})
        self.command("export-many", dest, a, b, fails=True)
        other = self.root / "versions"
        self.command("export-many", other, b, a, "--pattern", "{number} {id} - {artist}", "--format", "json")
        self.assertEqual({p.name for p in other.iterdir()}, {f"01 {b} - Day.json", f"02 {a} - Day.json"})
        self.assertEqual([p.read_bytes() for p in paths], before)
        paths[0].write_bytes(b"not audio")
        damaged = self.root / "damaged"
        self.command("export-many", damaged, a, b, fails=True)
        self.assertFalse(damaged.exists())
        self.assertFalse(list(self.root.glob(".gen-tracks-*")))

    def test_nondestructive_editing_duration_metadata_and_loudness(self):
        first, second = self.recording("one.flac", 6), self.recording("second.flac", 2)
        original = first.read_bytes()
        a = self.command("import", first)["ids"][0]
        b = self.command("import", second)["ids"][0]
        meta = self.command("edit", a, "--fields", json.dumps(dict(
            favorite=True, rating=5, review="winner", album="Test", artist="Alice")))

        def edit(**plan):
            result = self.command("edit-audio", a, "--plan", json.dumps(plan))
            return [self.command("show", i) for i in result["ids"]]

        for invalid in [dict(start=-2), dict(end=9), dict(start=2, end=1),
                        dict(mode="loop", repeats=80), dict(mode="split", cut=0),
                        dict(mode="join", append=a), dict(mode="join", append=999),
                        dict(high=99), dict(target=-60), dict(fade_in=5, fade_out=5)]:
            self.command("edit-audio", a, "--plan", json.dumps(invalid), fails=True)
        self.assertEqual(len(self.command("list")), 2)
        trimmed, = edit(start=0.25, end=4.75, title="Fading", fade_in=1, fade_out=0.5)
        self.assertAlmostEqual(trimmed["duration"], 4.5, places=2)
        self.assertEqual(trimmed["meta"]["title"], "Fading")
        self.assertEqual(trimmed["meta"]["artist"], "Alice")
        self.assertEqual(trimmed["meta"]["album"], "Test")
        self.assertEqual(trimmed["meta"]["rating"], 0)
        self.assertFalse(trimmed["meta"]["favorite"] or trimmed["meta"]["review"])
        self.assertLess(ord(trimmed["wave"][1]), ord(trimmed["wave"][130]))
        self.assertLess(ord(trimmed["wave"][-2]), ord(trimmed["wave"][130]))
        parts = edit(mode="split", cut=2.25)
        self.assertEqual([t["duration"] for t in parts], [2.25, 3.75])
        self.assertEqual([t["edit"]["part"] for t in parts], [1, 2])
        loop, = edit(mode="loop", start=1, end=2.5, repeats=3)
        self.assertAlmostEqual(loop["duration"], 4.5, places=2)
        joined, = edit(mode="join", append=b, bass=2, mid=-1, high=3)
        self.assertAlmostEqual(joined["duration"], 8, places=2)
        self.assertEqual(joined["edit"]["plan"]["append"], b)
        mastered, = edit(bass=-2, mid=2, high=1, target=-15)
        level = self.command("analyze", mastered["id"])["lufs"]
        self.assertAlmostEqual(level, -15, delta=0.35)
        for track in [trimmed, *parts, joined, loop, mastered]:
            self.assertEqual(track["recipe"]["parent"], a)
            self.assertEqual(track["source"], "edit")
            self.assertEqual(track["format"], "FLAC")
            self.assertTrue(Path(track["path"]).is_file())
        self.assertEqual(self.command("show", a)["meta"], meta)
        self.assertEqual(first.read_bytes(), original)
        self.assertFalse(list((self.root / "library").glob(".audition-*")))

    def test_sound_analysis_flags_duplicate_samples_but_never_changes_tags(self):
        source = self.recording("original.flac", 8)
        same, quiet = self.root / "different metadata.flac", self.root / "quiet.flac"
        subprocess.run(["ffmpeg", "-v", "error", "-i", source, "-c", "copy",
                        "-metadata", "title=Fair copy", same], check=True)
        subprocess.run(["ffmpeg", "-v", "error", "-i", source, "-af", "volume=0.5", quiet], check=True)
        files = [source, same, quiet]
        self.command("import", *files)
        ids = {Path(t["path"]): t["id"] for t in self.command("list")}
        meta = self.command("edit", ids[source], "--fields", '{"bpm":80,"key":"D minor"}')
        result = self.command("analyze", ids[source], "--similar")
        self.assertTrue(-30 < result["lufs"] < -12)
        self.assertEqual(result["matches"], [{"id": ids[same], "kind": "same"},
                                              {"id": ids[quiet], "kind": "near"}])
        self.assertEqual(self.command("show", ids[source])["meta"], meta)
        self.assertEqual(result, self.command("analyze", ids[source], "--similar"))
        self.command("edit", ids[same], "--review", "archive")
        quiet.write_bytes(b"damaged file")
        changed = self.command("analyze", ids[source], "--similar")
        self.assertEqual(changed["skipped"], 1)
        self.assertEqual(changed["matches"], [])
        self.assertEqual(self.command("show", ids[source])["meta"], meta)

    def test_snapshot_restores_library_and_covers_to_new_folder(self):
        path = self.recording()
        original = path.read_bytes()
        row = self.command("import", path)["ids"][0]
        cover = self.root / "art.png"
        subprocess.run(["ffmpeg", "-v", "error", "-f", "lavfi", "-i", "color=c=green:s=88x90",
                        "-frames:v", "1", "-update", "1", cover], check=True)
        meta = self.command("edit", row, "--rating", 5, "--review", "winner", "--artwork", cover)
        self.command("playlist", "smart", "Winners", "--rules", '{"min_rating":4}')
        snap = Path(self.command("backup")["file"])
        self.assertTrue(snap.is_file())
        self.assertEqual(snap.stat().st_mode & 0o077, 0)
        self.command("edit", row, "--title", "After backup")
        restore = self.root / "new folder"
        self.command("restore-backup", path, restore, fails=True)
        self.assertFalse(restore.exists())
        self.command("restore-backup", snap, restore)
        self.command("restore-backup", snap, restore, fails=True)
        self.assertEqual(self.command("show", row)["meta"]["title"], "After backup")
        self.env["GEN_TRACKS_HOME"] = str(restore)
        self.assertEqual(self.command("show", row)["meta"], meta)
        self.assertTrue((restore / "artwork" / (meta["artwork"]+".jpg")).is_file())
        self.assertEqual(self.command("playlists")[0]["members"], [row])
        self.assertTrue(self.command("queue")["paused"])
        self.assertEqual(path.read_bytes(), original)
        self.assertFalse(any(restore.rglob("*.flac")))

    def test_custom_cover_follows_export_and_reimport(self):
        audio = self.recording()
        track = self.command("import", audio)["ids"][0]
        cover = self.root / "sunrise picture.png"
        subprocess.run(["ffmpeg", "-nostdin", "-v", "error", "-f", "lavfi", "-i",
                        "color=c=turquoise:s=138x86", "-frames:v", "1", "-update", "1", cover], check=True)
        self.command("edit", track, "--fields", '{"artwork":"../../data"}', fails=True)
        self.command("edit", track, "--artwork", audio, fails=True)
        saved = self.command("edit", track, "--artwork", cover)
        self.assertRegex(saved["artwork"], r"^[0-9a-f]{16}$")
        cover.unlink()
        for ext in ("mp3", "flac"):
            path = self.root / f"new.{ext}"
            self.command("export", track, path)
            probe = subprocess.check_output(["ffprobe", "-v", "error", "-select_streams", "v:0",
                    "-show_entries", "stream=width,height:stream_disposition=attached_pic", "-of", "json", path])
            art = json.loads(probe)["streams"][0]
            self.assertEqual(art["width"], 600)
            self.assertEqual(art["height"], 600)
            self.assertEqual(art["disposition"]["attached_pic"], 1)
            new_id = self.command("import", path)["ids"][0]
            self.assertTrue(self.command("show", new_id)["meta"]["artwork"])
        self.command("edit", track, "--fields", '{"artwork":"","cover":5}')
        self.assertEqual(self.command("show", track)["meta"]["artwork"], "")

    def test_queue_never_starts_an_unavailable_model(self):
        result = self.command("check")
        music = self.command("models", "list", "--kind", "music")
        self.assertEqual(len(music), 12)
        self.assertEqual([m["id"] for m in result["status"]["models"]], [m["id"] for m in music])
        self.assertFalse(any(m["ready"] for m in result["status"]["models"]))
        self.command("generate", "Quiet night", "--enqueue", fails=True)
        self.command("generate", "--not-an-option", fails=True)
        self.assertEqual(self.command("queue")["jobs"], [])

    def test_artwork_catalog_defaults_and_requests_are_local(self):
        status = self.command("check")["status"]
        self.assertEqual(status["artwork"], {"model": "flux", "automatic": False})
        catalog = status["artworkModels"]
        self.assertEqual([m["id"] for m in catalog], ["flux", "qwen-image"])
        self.assertEqual([m["steps"] for m in catalog], [4, 20])
        self.assertEqual([m["downloadBytes"] for m in catalog], [5293871164, 18002625734])
        self.assertTrue(all(m["runtimeBytes"] == 0 and m["bundled"] for m in catalog))
        self.assertTrue(all(m["spaceNeeded"] == m["weightBytes"] for m in catalog))
        self.assertTrue(all(m["artwork"] and m["width"] == m["height"] == 1024 for m in catalog))
        self.assertTrue(all(not m["ready"] and not m["enabled"] for m in catalog))
        self.assertFalse(any(m.get("artwork") for m in status["models"]))
        self.assertEqual([m["id"] for m in self.command("models", "list") if m.get("artwork")],
                         ["flux", "qwen-image"])
        self.assertIn("FLUX", self.command("cover", "--prompt", "Night sky", fails=True))
        self.command("models", "artwork", "--automatic", "true", fails=True)
        self.assertFalse(self.command("models", "artwork")["automatic"])
        self.command("models", "artwork", "--model", "qwen-image")
        self.assertEqual(self.command("check")["status"]["artwork"]["model"], "qwen-image")
        self.assertIn("Qwen-Image", self.command("cover", "--prompt", "Snow", fails=True))
        self.assertIn("FLUX", self.command("cover", "--model", "flux", "--prompt", "Stars", fails=True))
        self.assertEqual(self.command("models", "artwork")["model"], "qwen-image")
        self.command("cover", "--apply", "--prompt", "No track", fails=True)
        self.command("cover", "--model", "turbo", "--prompt", "Snow", fails=True)
        self.command("cover", "--prompt", "  ", fails=True)
        self.command("cover", "--prompt", "x" * 2001, fails=True)
        self.command("models", "disable", "qwen-image")
        self.assertIn("off", self.command("cover", "--prompt", "Ice", fails=True))
        self.command("generate", "Guitar", "--model", "flux", "--enqueue", fails=True)
        self.assertIsNone(self.command("queue")["cover"])
        self.assertFalse((self.models / "Gen-Tracks").exists())
        self.assertEqual(self.command("resources")["workers"], [])
        self.assertEqual(self.command("cloud", "usage")["models"], [])

    def test_hardware_catalog_search_and_selection_are_offline(self):
        self.env.update(GEN_TRACKS_BACKEND="auto", GGML_DISABLE_VULKAN="1")
        gpu = self.root / "nvidia-smi"
        gpu.write_text("#!/bin/sh\nexit 1\n")
        gpu.chmod(0o700)
        self.env["PATH"] = str(self.root) + os.pathsep + self.env["PATH"]

        def query(*args):
            return {m["id"]: m for m in self.command("models", "list", *args)}

        native = {"minimax-gguf", "gguf-turbo", "gguf-sft", "gguf-xl-sft", "sa3-medium", "sa3-small", "flux", "qwen-image"}
        vulkan = native if os.environ.get("GEN_TRACKS_TEST_VULKAN", "1") == "1" else set()
        voices = {"kokoro", "qwen", "chatterbox"}
        stems = {"htdemucs"}
        all_models = query()
        self.assertEqual(len(all_models), 18)
        self.assertEqual(set(query("--kind", "music", "-q", "Stable Audio")), {"sa3-small", "sa3-medium"})
        self.assertEqual(set(query("--kind", "speech")), voices)
        self.assertEqual(set(query("--kind", "stems", "-q", "Hybrid Demucs")), stems)
        self.assertEqual(set(query("--device", "cpu")), native | voices | stems)
        self.assertEqual(set(query("--device", "AMD")), vulkan)
        self.assertEqual(set(query("--device", "intel")), vulkan)
        self.assertEqual(set(query("--device", "vulkan")), vulkan)
        self.assertEqual(set(query("--hardware", "cpu,amd")), native | voices | stems)
        self.assertEqual(set(query("--device", "nvidia")), (set(all_models) - native - {"kokoro"}) | vulkan)
        self.assertEqual(set(query("--device", "cuda")), set(all_models) - native - {"kokoro"})
        self.assertEqual(set(query("--kind", "Music", "-q", "Turbo  GGUF")), {"gguf-turbo"})
        self.assertEqual(set(query("--kind", "speech", "--query", "SERENA")), {"qwen"})
        self.assertEqual(set(query("--device", "amd", "-q", "Qwen")), vulkan & {"qwen-image"})
        self.assertEqual(query("--device", "amd", "--kind", "speech"), {})
        self.assertEqual(query("-q", "unknown script"), {})
        compatible = query("--compatible")
        self.assertEqual(set(compatible), {k for k,v in all_models.items() if v["compatible"]})
        self.assertTrue(set(compatible).issubset(native | voices | stems))
        self.assertTrue(all(m["device"]["backend"] == "CPU" for m in compatible.values()))
        self.assertFalse(any(m["ready"] for m in all_models.values()))
        self.assertIn("NVIDIA", all_models["turbo"]["deviceError"])
        self.assertTrue(all(m["weightBytes"] == m["downloadBytes"] for m in all_models.values()))
        self.command("models", "list", "--device", "unknown", fails=True)
        self.assertFalse((self.models / "Gen-Tracks").exists())
        gpu.write_text("#!/bin/sh\necho 'Example NVIDIA, 7100, 8192'\n")
        gpu.chmod(0o700)
        nvidia = query()
        self.assertEqual(nvidia["turbo"]["device"]["backend"], "CUDA")
        self.assertEqual(nvidia["qwen"]["device"]["backend"], "CUDA")
        self.assertEqual(nvidia["chatterbox"]["device"]["backend"], "CUDA")
        self.assertEqual(nvidia["kokoro"]["device"]["backend"], "CPU")
        self.assertGreater(nvidia["qwen"]["spaceNeeded"], all_models["qwen"]["spaceNeeded"])
        self.assertTrue(all(not nvidia[voice]["enabled"] for voice in voices))
        self.assertTrue(all(nvidia[voice]["runtimeBytes"] > 0 for voice in voices))
        gpu.write_text("#!/bin/sh\necho 'Example NVIDIA, 3600, 8192'\n")
        limited = query("--kind", "speech")
        self.assertEqual(limited["qwen"]["device"]["backend"], "CUDA")
        self.assertNotEqual(limited["chatterbox"].get("device", {}).get("backend"), "CUDA")
        self.assertEqual(limited["chatterbox"]["spaceNeeded"], nvidia["chatterbox"]["spaceNeeded"])
        for free in (0, 16):
            gpu.write_text(f"#!/bin/sh\necho 'Example NVIDIA, {free}, 8192'\n")
            busy = query()
            for name in ("chatterbox", "qwen"):
                self.assertEqual(busy[name]["setupBackend"], "CUDA")
                self.assertNotEqual(busy[name].get("device", {}).get("backend"), "CUDA")
            for name in ("flash", "turbo", "xl-sft", "minimax"):
                self.assertTrue(busy[name]["hardwareSupported"])
                self.assertFalse(busy[name]["compatible"])
                self.assertTrue(busy[name]["busy"])
                self.assertIn("free VRAM", busy[name]["deviceError"])
                self.assertNotIn(name, query("--compatible", "--kind", "music"))
        self.assertFalse((self.models / "Gen-Tracks").exists())

        # A legacy CPU-only installation can opt into CUDA without fetching its weights again.
        root = Path(busy["qwen"]["path"])
        python = root / ".venv/bin/python"
        python.parent.mkdir(parents=True)
        python.write_text("#!/bin/sh\nexit 1\n")
        python.chmod(0o700)
        (root / ".gen-tracks").write_text("gen-tracks-v1\n")
        (root / ".cpu-only").touch()
        catalog = json.loads((Path(__file__).resolve().parents[1] / "src/podcast/voices.json").read_text())
        for name, (_, size, _) in catalog["qwen"].items():
            path = root / "weights" / name
            path.parent.mkdir(parents=True, exist_ok=True)
            with path.open("wb") as out:
                out.truncate(size)
        (root / ".voice-v1").write_text("qwen")
        offer = query("--kind", "speech")["qwen"]
        self.assertTrue(offer["ready"] and offer["cpuOnly"] and offer["cudaUpgrade"])
        self.assertEqual(offer["downloadBytes"], 0)
        self.assertGreater(offer["runtimeBytes"], 0)
        gpu.write_text("#!/bin/sh\necho 'Small GPU, 1500, 2048'\n")
        self.assertFalse(query("--kind", "speech")["qwen"]["cudaUpgrade"])

    def test_existing_minimax_cuda_runner_is_discoverable_and_preserved(self):
        self.env.update(GGML_DISABLE_VULKAN="1")
        gpu = self.root / "nvidia-smi"
        gpu.write_text("#!/bin/sh\necho 'Example NVIDIA, 8000, 8192'\n")
        gpu.chmod(0o700)
        self.env["PATH"] = str(self.root) + os.pathsep + self.env["PATH"]
        root = self.models / "Gen-Tracks/minimax-gguf"
        (root / "build-mm").mkdir(parents=True)
        (root / ".gen-tracks").write_text("gen-tracks-v1\n")
        (root / ".runtime-v1").write_text("x" * 40)
        (root / ".cache-types-v1").write_text("1")
        runner = root / "build-mm/mm-synth"
        runner.write_text("#!/bin/sh\nexit 1\n")
        runner.chmod(0o700)
        def catalog():
            return {m["id"]: m for m in self.command("models", "list", "--device", "cuda", "-q", "cuda")}
        self.assertEqual(catalog()["minimax-gguf"]["device"]["backend"], "CUDA")
        self.env["GEN_TRACKS_BACKEND"] = "cpu"
        self.assertNotEqual(catalog()["minimax-gguf"].get("device", {}).get("backend"), "CUDA")
        self.env.update(GEN_TRACKS_BACKEND="auto", GEN_TRACKS_GPU="0000:04:00.0")
        self.assertIn("selected GPU", catalog()["minimax-gguf"]["deviceError"])
        runner.unlink()
        self.assertNotIn("minimax-gguf", catalog())

    def test_native_ace_shared_files_and_default_art_and_voice_cache(self):
        self.env.pop("GEN_TRACKS_MODELS")
        self.env.update(GEN_TRACKS_BACKEND="cpu", GGML_DISABLE_VULKAN="1")
        base = self.root / "cache/gen-tracks/models"

        def entries():
            return {m["id"]: m for m in self.command("models", "list")}

        before = entries()
        self.assertEqual(Path(before["flux"]["path"]), base / "artwork")
        self.assertEqual(Path(before["qwen"]["path"]), base / "speech/qwen")
        self.assertEqual(Path(before["gguf-sft"]["path"]), base / "ace-gguf")
        for model, size in [("sa3-small", 2276948512), ("sa3-medium", 5754163808)]:
            self.assertEqual(Path(before[model]["path"]), base / "stable-audio")
            self.assertEqual(before[model]["weightBytes"], size)
            self.assertFalse(before[model]["reference"])
            self.assertTrue(before[model]["section"])
            self.assertEqual(before[model]["maxSection"], 260)
            self.assertEqual((before[model]["min"], before[model]["max"]), (10, 300))
        self.assertFalse(before["minimax-gguf"]["section"])
        self.assertTrue(before["gguf-sft"]["section"])
        self.assertEqual(before["gguf-sft"]["maxSection"], 90)
        self.assertFalse(base.exists())
        self.assertEqual(before["gguf-turbo"]["weightBytes"], 4380940544)
        self.assertEqual(before["gguf-sft"]["weightBytes"], 4380940480)
        catalog = json.loads((Path(__file__).resolve().parents[1] / "src/models/catalog.json").read_text())
        common = base / "ace-gguf/weights"
        common.mkdir(parents=True)
        for name, (size, _) in (catalog["ace-gguf"]["files"] | catalog["ace-lm-small"]["files"]).items():
            with (common / name).open("wb") as stream:
                stream.truncate(size)
        shared = base / "stable-audio/weights"
        shared.mkdir(parents=True)
        for name, (size, _) in catalog["sa3-text"]["files"].items():
            with (shared / name).open("wb") as stream:
                stream.truncate(size)
        after = entries()
        self.assertEqual(after["gguf-turbo"]["downloadBytes"], 2549528000)
        self.assertEqual(after["gguf-sft"]["downloadBytes"], 2549527936)
        self.assertEqual(after["gguf-xl-sft"]["downloadBytes"], 9763152352)
        self.assertEqual(after["sa3-small"]["downloadBytes"], 1136780896)
        self.assertEqual(after["sa3-medium"]["downloadBytes"], 4613996192)
        for name in ("gguf-turbo", "gguf-sft", "gguf-xl-sft"):
            self.assertTrue(after[name]["reference"])
        self.env["GEN_TRACKS_BACKEND"] = "vulkan"
        for name in ("gguf-turbo", "gguf-sft", "gguf-xl-sft", "sa3-small", "sa3-medium", "flux", "qwen-image"):
            self.assertIn("Vulkan", self.command("models", "install", name, fails=True))
        self.assertFalse((base / "artwork").exists())

    def test_embedded_gguf_preflight_and_cache(self):
        def gguf():
            return next(m for m in self.command("models", "list") if m["id"] == "minimax-gguf")

        self.env.pop("GEN_TRACKS_MODELS")
        self.env.update(GEN_TRACKS_BACKEND="auto", GGML_DISABLE_VULKAN="1")
        cache = self.root / "cache/gen-tracks/models/minimax-gguf"
        entry = gguf()
        self.assertEqual(Path(entry["path"]), cache)
        self.assertFalse(cache.exists())
        self.assertEqual(entry["spaceNeeded"], entry["weightBytes"])
        self.assertEqual(entry["requires"], [])
        if "device" in entry:
            self.assertEqual(entry["device"]["backend"], "CPU")
        else:
            self.assertIn("system memory", entry["deviceError"])
        self.env["GEN_TRACKS_BACKEND"] = "vulkan"
        self.assertIn("Vulkan", gguf()["deviceError"])
        self.assertIn("Vulkan", self.command("models", "install", "minimax-gguf", fails=True))
        self.assertFalse(cache.exists())
        self.env["GEN_TRACKS_BACKEND"] = "unknown"
        self.assertIn("GEN_TRACKS_BACKEND", gguf()["deviceError"])
        legacy = self.models / "Gen-Tracks/minimax-gguf"
        legacy.mkdir(parents=True)
        self.assertEqual(Path(gguf()["path"]), legacy)
        # Changing the target folder should find weights in the default cache.
        (cache / "weights").mkdir(parents=True)
        (cache / ".gen-tracks").write_text("gen-tracks-v1\n")
        manifest = Path(__file__).resolve().parents[1] / "src/models/catalog.json"
        name, (size, _) = next(iter(json.loads(manifest.read_text())["gguf"]["files"].items()))
        with (cache / "weights" / name).open("wb") as out:
            out.truncate(size)
        self.assertEqual(gguf()["cachedBytes"], size)

    def test_local_model_download_estimate_reuses_only_known_files(self):
        manifest = Path(__file__).resolve().parents[1] / "src/models/catalog.json"
        gguf = json.loads(manifest.read_text())["gguf"]

        def estimate():
            return next(m for m in self.command("models", "list") if m["id"] == "minimax-gguf")

        original = estimate()
        self.assertEqual(original["downloadBytes"], original["weightBytes"])
        parts = list(gguf["files"].items())
        file, (size, _) = parts[0]
        # Sizes are candidates for reuse. Setup verifies content before copying.
        with (self.models / file).open("wb") as out:
            out.truncate(size)
        hub = Path(self.env["HF_HUB_CACHE"])
        blobs = hub / ("models--" + gguf["repo"].replace("/", "--")) / "blobs"
        blobs.mkdir(parents=True)
        _, (cached, digest) = parts[1]
        with (blobs / digest).open("wb") as out:
            out.truncate(cached)
        missing, (full, _) = parts[2]
        directory = self.models / "Gen-Tracks/minimax-gguf/weights"
        directory.mkdir(parents=True)
        (directory / (missing + ".part")).write_bytes(b"part")
        with (self.models / missing).open("wb") as out:
            out.truncate(full - 1)
        new = estimate()
        self.assertFalse(new["ready"])
        self.assertTrue(new["partial"])
        self.assertEqual(new["cachedBytes"], size + cached)
        self.assertEqual(new["downloadBytes"], original["downloadBytes"] - size - cached - 4)
        self.assertEqual(new["spaceNeeded"], original["spaceNeeded"] - 4)

    def test_local_models_detect_cargo_outside_launcher_path(self):
        self.env["PATH"] = str(self.root / "launcher")
        self.env.pop("CARGO_HOME", None)

        def missing():
            return next(m["requires"] for m in self.command("models", "list") if m["id"] == "flash")

        self.assertIn("cargo", missing())
        cargo = self.root / ".cargo/bin/cargo"
        cargo.parent.mkdir(parents=True)
        cargo.symlink_to("/usr/bin/false")
        self.assertNotIn("cargo", missing())
        self.assertIn("cc", missing())
        self.assertIn("nvidia-smi", missing())
        self.assertIn("Install", self.command("models", "install", "flash", fails=True))
        self.assertFalse((self.models / "Gen-Tracks").exists())

    def test_local_model_switches_and_minimax_preflight(self):
        by_id = lambda rows: {m["id"]: m for m in rows}
        catalog = by_id(self.command("models", "list"))
        for name in ("minimax", "minimax-gguf"):
            self.assertEqual((catalog[name]["min"], catalog[name]["max"]), (10, 300))
            self.assertFalse(catalog[name]["reference"])
            self.assertFalse(catalog[name]["enabled"])
            self.assertGreater(catalog[name]["downloadBytes"], 8_000_000_000)
        self.assertFalse((self.models / "Gen-Tracks").exists())
        self.command("models", "enable", "minimax", fails=True)
        self.command("models", "install", "../external", fails=True)
        self.command("models", "disable", "lyria-4", fails=True)
        self.assertFalse((self.models / "Gen-Tracks").exists())

        # Sparse files exercise the fast installed-file check. A render is
        # never started and no network or Python packages are needed.
        self.command("pause")
        root = self.models / "Gen-Tracks/minimax"
        catalog_path = Path(__file__).resolve().parents[1] / "src/models/catalog.json"
        groups = json.loads(catalog_path.read_text())
        for group in ("int8", "w4a8"):
            for name, (size, _) in groups[group]["files"].items():
                asset = root / "weights" / name
                asset.parent.mkdir(parents=True, exist_ok=True)
                with asset.open("wb") as stream:
                    stream.truncate(size)
        for name in ("ui/comfy_extras/nodes_minimax_music.py", "ui/comfy/ldm/minimax_music/ar.py",
                     ".runtime-v1"):
            target = root / name
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_text("a" * 40)
        stamp = root / ".ready-minimax-v1"
        stamp.write_text("minimax\n")
        (root / ".gen-tracks").write_text("gen-tracks-v1\n")
        python = root / ".venv/bin/python"
        python.parent.mkdir(parents=True)
        python.symlink_to("/usr/bin/false")
        self.assertTrue(by_id(self.command("models", "list"))["minimax"]["enabled"])
        args = ["generate", "Muted brass and piano", "--model", "minimax", "--enqueue"]
        self.assertIn("300", self.command(*args, "--seconds", 301, fails=True))
        self.assertIn("reference", self.command(*args, "--reference", self.recording(), fails=True))
        jobs = self.command(*args, "--seconds", 300, "--seed", 41, "--count", 2,
                            "--settings", '{"lm_guidance":2.0,"steps":27}')["queued"]
        self.assertEqual(len(jobs), 2)
        disabled = by_id(self.command("models", "disable", "minimax"))["minimax"]
        self.assertTrue(disabled["ready"])
        self.assertFalse(disabled["enabled"])
        self.assertIn("off", self.command(*args, fails=True))
        queue = self.command("queue")["jobs"]
        self.assertEqual([j["recipe"]["seed"] for j in queue], [41, 42])
        self.assertEqual(queue[0]["recipe"]["settings"]["steps"], 27)
        self.assertTrue(by_id(self.command("models", "enable", "minimax"))["minimax"]["enabled"])
        self.assertEqual(by_id(self.command("models", "install", "minimax"))["minimax"]["downloadBytes"], 0)
        # Detect a same-size replacement without rehashing on every listing.
        later = stamp.stat().st_mtime_ns + 1_000_000_000
        os.utime(asset, ns=(later, later))
        changed = by_id(self.command("models", "list"))["minimax"]
        self.assertFalse(changed["ready"])
        self.assertTrue(changed["repair"])
        self.assertIn("changed", changed["reason"])
        asset.write_bytes(b"partial")
        broken = by_id(self.command("models", "list"))["minimax"]
        self.assertFalse(broken["ready"])
        self.assertTrue(broken["partial"])
        self.assertGreater(broken["downloadBytes"], 0)

    def step_runtime(self):
        root = self.models / "ACE-Step-1.5"
        for path in ("acestep/inference.py", "checkpoints/vae/diffusion_pytorch_model.safetensors",
                     "checkpoints/acestep-5Hz-lm-0.6B/model.safetensors",
                     "checkpoints/Qwen3-Embedding-0.6B/model.safetensors",
                     "checkpoints/acestep-v15-turbo/config.json",
                     "checkpoints/acestep-v15-turbo/model.safetensors"):
            sample = root / path
            sample.parent.mkdir(parents=True, exist_ok=True)
            sample.write_bytes(b"placeholder")
        python = root / ".venv/bin/python"
        python.parent.mkdir(parents=True)
        return python

    def test_local_worker_pause_cancel_and_parent_crash(self):
        # Stand in for the ACE adapter. Keep one take open until the test
        # allows it to finish, retaining the real controller and render lock.
        sample = self.recording(seconds=10)
        self.env["GT_FIXTURE"] = str(sample)
        gate = sample.with_suffix(".ready")
        python = self.step_runtime()
        language = self.models / "ACE-Step-1.5/checkpoints/acestep-5Hz-lm-0.6B"
        (language / "config.json").write_text('{"model_type":"qwen3"}')
        python.write_text("""#!/usr/bin/env python3
import json, os, shutil, sys, time
from pathlib import Path
sample = Path(os.environ["GT_FIXTURE"])
for line in sys.stdin:
    deadline = time.monotonic() + 15
    while not sample.with_suffix(".ready").exists():
        assert time.monotonic() < deadline
        time.sleep(.025)
    shutil.copyfile(sample, json.loads(line)["output"])
    print('GT:{"done":true,"metadata":{}}', flush=True)
""")
        python.chmod(0o700)
        # No NVIDIA hardware is needed. Ignore an installed system sensor.
        sensor = self.root / "nvidia-smi"
        sensor.write_text("#!/bin/sh\nexit 1\n")
        sensor.chmod(0o700)
        self.env["PATH"] = str(self.root) + os.pathsep + self.env["PATH"]

        def start():
            owner = subprocess.Popen([APP, "resume", "--json"], env=self.env,
                                     stdout=subprocess.PIPE, stderr=subprocess.PIPE)

            def cleanup():
                if owner.poll() is None:
                    owner.kill()
                owner.communicate(timeout=5)

            self.addCleanup(cleanup)
            end = time.monotonic() + 8
            while owner.poll() is None and time.monotonic() < end:
                rows = self.command("resources")["workers"]
                if rows:
                    self.assertEqual(len(rows), 1)
                    self.assertEqual(rows[0]["model"], "turbo")
                    self.assertEqual(rows[0]["pid"], rows[0]["processes"][0]["pid"])
                    return owner, rows[0]
                time.sleep(.04)
            self.fail("The controlled worker never became visible")

        def released(pid):
            path = Path(f"/proc/{pid}/stat")
            end = time.monotonic() + 5
            while time.monotonic() < end:
                try:
                    if path.read_bytes().rsplit(b")", 1)[1].split()[0] in (b"Z", b"X"):
                        break
                except (FileNotFoundError, ProcessLookupError):
                    break
                time.sleep(.03)
            else:
                self.fail(f"Model process {pid} survived shutdown")
            self.assertEqual(self.command("resources")["workers"], [])

        create = ["generate", "Quiet night", "--model", "turbo", "--seconds", 10, "--enqueue"]
        first, second = self.command(*create, "--count", 2)["queued"]
        owner, worker = start()
        self.assertEqual(worker["language_model"], "acestep-5Hz-lm-0.6B")
        self.assertEqual(worker["architecture"], "qwen3")
        self.command("pause")
        self.assertTrue(Path(f"/proc/{worker['pid']}").is_dir())
        gate.touch()
        out, err = owner.communicate(timeout=10)
        self.assertEqual(owner.returncode, 0, err)
        self.assertEqual({j["id"]: j["state"] for j in json.loads(out)["jobs"]},
                         {first: "complete", second: "queued"})
        released(worker["pid"])

        gate.unlink()
        owner, worker = start()
        self.command("cancel", second)
        out, err = owner.communicate(timeout=10)
        self.assertEqual(owner.returncode, 0, err)
        self.assertIn("canceled", [j["state"] for j in json.loads(out)["jobs"]])
        released(worker["pid"])

        last = self.command(*create, "--settings", '{"thinking":false}')["queued"][0]
        owner, worker = start()
        self.assertIsNone(worker["language_model"])
        self.assertIsNone(worker["architecture"])
        owner.kill()
        owner.communicate(timeout=5)
        released(worker["pid"])
        recovered = self.command("resume")["jobs"]
        self.assertEqual(next(j["state"] for j in recovered if j["id"] == last), "failed")

    def test_editable_song_plan_and_consent(self):
        base = ["generate", "Railway lights", "--genre", "Deep House", "--model", "turbo", "--seed", 24]
        options = ["--mode", "album", "--title", "Window Seat", "--diversity", 78, "--count", 5]
        plan = self.command(*base, *options, "--plan")
        self.assertEqual(plan["name"], "Window Seat")
        self.assertEqual(plan["mode"], "album")
        self.assertEqual(len(set(t["prompt"] for t in plan["tracks"])), 5)
        self.assertEqual(len(set(t["title"] for t in plan["tracks"])), 5)
        self.assertEqual(self.command("queue")["jobs"], [])
        self.command(*base, *options, "--plan", "--openrouter", "openrouter/free", fails=True)
        self.command(*base, "--mode", "album", "--count", 1, "--plan", fails=True)
        self.command(*base, "--mode", "album", "--count", 2, "--diversity", 101, "--plan", fails=True)
        self.command(*base, *options, "--plan", "--compare", "flash", fails=True)
        self.assertEqual(self.command(*base, *options, "--plan"), plan)
        self.step_runtime().symlink_to("/usr/bin/false")
        self.command("pause")
        path = self.root / "plan.json"
        plan["tracks"][1].update(title="Late Train", prompt="Soft piano under a distant rolling pulse", bpm=118)
        path.write_text(json.dumps(plan))
        args = [*base, "--enqueue", "--from-plan", path]
        result = self.command(*args)
        self.assertEqual(len(result["queued"]), 5)
        self.command(*args, fails=True)
        jobs = self.command("queue")["jobs"]
        self.assertEqual(len(jobs), 5)
        for index, job in enumerate(jobs):
            self.assertEqual(job["batch"], result["queued"][0])
            self.assertEqual(job["playlist"], result["playlist"])
            self.assertEqual(job["recipe"]["album"], "Window Seat")
            self.assertEqual(job["recipe"]["seed"], 24+index)
            for field, expected in plan["tracks"][index].items():
                self.assertEqual(job["recipe"][field], expected)
        self.command(*base, "--mode", "collection", "--count", 3, "--enqueue", "--playlist", result["playlist"])
        jobs = self.command("queue")["jobs"]
        self.assertEqual(len(jobs), 8)
        self.assertNotIn("album", jobs[-1]["recipe"])
        self.assertEqual(jobs[-1]["playlist"], result["playlist"])

    def test_album_renders_individual_tracks_in_order(self):
        # Use the actual worker protocol with fixture audio so the entire
        # render, metadata, publishing and playlist path runs without a GPU.
        self.env["GT_FIXTURE"] = str(self.recording(seconds=10))
        python = self.step_runtime()
        python.write_text("""#!/usr/bin/env python3
import json, os, shutil, sys
for line in sys.stdin:
    job = json.loads(line)
    assert "Deep House" in job["caption"]
    shutil.copyfile(os.environ["GT_FIXTURE"], job["output"])
    print('GT:{"done":true,"metadata":{}}', flush=True)
""")
        python.chmod(0o700)
        jobs = self.command("generate", "Passing lights", "--model", "turbo", "--seconds", 10,
                            "--genre", "Deep House", "--mode", "album", "--count", 3,
                            "--seed", 32, "--title", "Last Train")
        self.assertEqual(len(jobs), 3)
        self.assertTrue(all(j["state"] == "complete" for j in jobs))
        self.assertEqual(len(set(j["recipe"]["prompt"] for j in jobs)), 3)
        playlist, = self.command("playlists")
        self.assertEqual(playlist["name"], "Last Train")
        self.assertEqual(playlist["members"], [j["track"] for j in jobs])
        for j in jobs:
            track = self.command("show", j["track"])
            self.assertEqual(track["meta"]["album"], "Last Train")
            self.assertEqual(track["meta"]["genre"], "Deep House")
            self.assertEqual(track["meta"]["title"], j["recipe"]["title"])
            self.assertEqual(track["recipe"]["prompt"], j["recipe"]["prompt"])
            self.assertTrue(Path(track["path"]).is_file())

    def test_staged_batch_and_reference(self):
        # Satisfy the file preflight only. The queue is paused throughout.
        recording = self.recording("snippet.wav", 34)
        python = self.step_runtime()
        python.symlink_to("/usr/bin/false")
        self.command("pause")
        params = ["generate", "Quiet night", "--model", "turbo", "--seconds", 25,
                  "--seed", 77, "--reference", recording, "--reference-start", 2, "--enqueue"]
        too_late = [*params[:-2], 5, "--enqueue"]
        self.assertIn("30 seconds", self.command(*too_late, fails=True))
        self.command(*params, "--count", 0, fails=True)
        self.command(*params, "--settings", '{"steps":900}', fails=True)
        self.assertEqual(self.command("queue")["jobs"], [])
        ids = self.command(*params, "--count", 3, "--settings", '{"steps":9}')["queued"]
        queue = self.command("queue")
        self.assertTrue(queue["paused"])
        self.assertEqual(len(queue["jobs"]), 3)
        self.assertEqual([job["recipe"]["seed"] for job in queue["jobs"]], [77,78,79])
        for job in queue["jobs"]:
            self.assertEqual(job["recipe"]["reference"]["offset"], 2)
            self.assertEqual(job["recipe"]["settings"]["steps"], 9)
        self.assertEqual(self.command("cancel", ids[0])["state"], "canceled")
        self.assertEqual(self.command("retry", ids[0])["state"], "queued")
        self.assertEqual([j["id"] for j in self.command("queue")["jobs"]], [*ids[1:],ids[0]])
        track = self.command("import", recording)["ids"][0]
        base = ["generate", "Soft piano", "--parent", track, "--model", "turbo", "--enqueue"]
        for params in (["--extend", 2], ["--extend", 91], ["--replace", 0, 34],
                       ["--insert-at", 15], ["--extend", 10, "--insert-at", 15],
                       ["--replace", 6, 36], ["--replace", 6, 6.8],
                       ["--replace", 3, 9, "--reference", recording]):
            self.command(*base, *params, fails=True)
        self.command(*base, "--extend", 12)
        self.command(*base, "--replace", 3.3, 9.5, "--count", 2)
        extension, first, second = [j["recipe"] for j in self.command("queue")["jobs"][-3:]]
        self.assertEqual(extension["seconds"], 46)
        self.assertEqual(extension["change"], {"mode":"extend","seconds":12})
        self.assertFalse(extension["settings"]["thinking"])
        self.assertEqual(first["change"], {"mode":"replace","start":3.3,"end":9.5})
        self.assertEqual(first["parent"], track)
        self.assertEqual(first["seconds"], 34)
        self.assertNotEqual(first["seed"], second["seed"])


if __name__ == "__main__":
    unittest.main()
