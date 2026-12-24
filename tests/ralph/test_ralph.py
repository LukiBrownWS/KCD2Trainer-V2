"""Tests of the Ralph task queue (scripts/ralph.py) and of the runner loop that drains it."""
import json
import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

SCRIPTS = Path(__file__).resolve().parents[2] / "scripts"
CLI = SCRIPTS / "ralph.py"
BASH = os.environ.get("RALPH_TEST_BASH", r"C:\msys64\usr\bin\bash.exe")

# Stands in for `claude -p`: logs the task, can queue another one mid-run, writes the report.
FAKE_CLAUDE = r"""#!/bin/sh
prompt=$(cat)
report=$(printf '%s\n' "$prompt" | sed -n 's/^REPORT_FILE: //p' | tr -d '\r')
if [ -z "$report" ]; then echo spec >> "$FAKE_LOG"; exit 0; fi
task=$(printf '%s\n' "$prompt" | sed -n '/^--- ZADANIE ---$/{n;p;}' | tr -d '\r')
echo "$task" >> "$FAKE_LOG"
if [ "$task" = first ]; then python "$FAKE_CLI" task "added while first ran" > /dev/null; fi
if [ "$task" = broken ]; then exit 7; fi
if [ "$task" = hang ]; then sleep 60; fi
if [ "$task" = silent ]; then exit 0; fi
printf 'STATUS: done\nok\n' > "$report"
"""


class Base(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)
        self.home = self.root / ".ralph"
        self.env = dict(os.environ, RALPH_HOME=self.home.as_posix(), PYTHONIOENCODING="utf-8")

    def tearDown(self):
        self.tmp.cleanup()

    def cli(self, *args, check=True):
        p = subprocess.run([sys.executable, str(CLI), *args], cwd=self.root, env=self.env,
                           capture_output=True, encoding="utf-8")
        if check:
            self.assertEqual(p.returncode, 0, p.stderr)
        return p

    def queue(self):
        return json.loads((self.home / "queue.json").read_text(encoding="utf-8"))

    def statuses(self):
        return {t["text"]: t["status"] for t in self.queue()["tasks"]}


class Queue(Base):
    def test_tasks_are_stored_with_full_text(self):
        self.cli("task", "Zażółć gęślą jaźń\ndruga linia")
        t = self.queue()["tasks"][0]
        self.assertEqual((t["id"], t["text"], t["priority"], t["status"]),
                         (1, "Zażółć gęślą jaźń\ndruga linia", "normal", "pending"))
        self.assertTrue(t["added"])
        self.assertIn("Zażółć", self.cli("tasks").stdout)

    def test_high_priority_goes_first_then_order_of_adding(self):
        self.cli("task", "a")
        self.cli("task", "b")
        self.cli("task", "--priority", "high", "c")
        order = [self.cli("next").stdout.strip() for _ in range(3)]
        self.assertEqual(order, ["3", "1", "2"])
        self.assertEqual(self.cli("next", check=False).returncode, 3)

    def test_pause_stops_new_tasks_but_accepts_them(self):
        self.cli("pause")
        self.cli("task", "a")
        self.assertEqual(self.cli("next", check=False).returncode, 3)
        self.assertIn("wstrzymana", self.cli("status").stdout)
        self.cli("resume")
        self.assertEqual(self.cli("next").stdout.strip(), "1")

    def test_only_pending_tasks_can_be_cancelled(self):
        self.cli("task", "a")
        self.cli("task", "b")
        self.cli("next")
        self.assertNotEqual(self.cli("cancel", "1", check=False).returncode, 0)
        self.cli("cancel", "2")
        self.assertEqual(self.statuses(), {"a": "running", "b": "cancelled"})
        self.assertNotEqual(self.cli("cancel", "9", check=False).returncode, 0)

    def test_restart_returns_the_interrupted_task_to_the_queue(self):
        self.cli("task", "a")
        self.cli("next")
        self.cli("recover")
        self.assertEqual(self.statuses(), {"a": "pending"})
        self.cli("next")
        self.assertIn("przerwan", (self.home / "tasks" / "1.prompt.md").read_text(encoding="utf-8"))

    def test_a_second_runner_cannot_requeue_the_task_of_a_live_one(self):
        self.cli("task", "a")
        self.cli("next")
        (self.home / "heartbeat").write_text("")
        self.assertNotEqual(self.cli("recover", check=False).returncode, 0)
        self.assertEqual(self.statuses(), {"a": "running"})

    def test_parallel_adds_lose_nothing(self):
        procs = [subprocess.Popen([sys.executable, str(CLI), "task", f"t{i}"], env=self.env,
                                  stdout=subprocess.DEVNULL) for i in range(20)]
        self.assertEqual([p.wait() for p in procs], [0] * 20)
        tasks = self.queue()["tasks"]
        self.assertEqual(sorted(t["id"] for t in tasks), list(range(1, 21)))

    def test_damaged_queue_is_never_overwritten(self):
        self.home.mkdir(parents=True)
        (self.home / "queue.json").write_text("{broken", encoding="utf-8")
        self.assertNotEqual(self.cli("task", "a", check=False).returncode, 0)
        self.assertEqual((self.home / "queue.json").read_text(encoding="utf-8"), "{broken")


@unittest.skipUnless(Path(BASH).exists(), "MSYS2 bash not found")
class Runner(Base):
    def run_loop(self, spec_status="closed", **env):
        spec = self.root / "spec.md"
        spec.write_text(f"---\nstatus: {spec_status}\n---\nbody\n", encoding="utf-8")
        fake = self.root / "bin"
        fake.mkdir(exist_ok=True)
        (fake / "claude").write_text(FAKE_CLAUDE, encoding="utf-8", newline="\n")
        log = self.root / "order.log"
        e = dict(self.env, FAKE_LOG=log.as_posix(), FAKE_CLI=CLI.as_posix(), RALPH_EXIT_WHEN_IDLE="1",
                 RALPH_QUEUE=CLI.as_posix(), MSYS2_PATH_TYPE="inherit", MSYSTEM="UCRT64", **env)
        # MSYS2's own cygpath (Git's maps /tmp elsewhere), and never fall through to a real claude
        script = ('d="$(/usr/bin/cygpath -u "$1")"; chmod +x "$d/claude"; export PATH="$d:/usr/bin:$PATH"; '
                  '[ "$(command -v claude)" = "$d/claude" ] || exit 99; exec bash "$2" "$3" "$4" claude ""')
        p = subprocess.run([BASH, "-c", script, "x", fake.as_posix(), (SCRIPTS / "ralph-loop.sh").as_posix(),
                            spec.as_posix(), self.root.as_posix()],
                           env=e, capture_output=True, encoding="utf-8", errors="replace", timeout=120)
        self.assertEqual(p.returncode, 0, p.stdout + p.stderr)
        return log.read_text(encoding="utf-8").split("\n")[:-1] if log.exists() else []

    def test_runs_queued_tasks_including_one_added_during_work(self):
        self.cli("task", "first")
        self.cli("task", "second")
        self.assertEqual(self.run_loop(), ["first", "second", "added while first ran"])
        self.assertEqual(set(self.statuses().values()), {"done"})
        self.assertIn("ok", self.queue()["tasks"][0]["result"])

    def test_failure_or_missing_report_is_recorded_and_the_queue_goes_on(self):
        for name in ("broken", "silent", "fine"):
            self.cli("task", name)
        self.run_loop()
        self.assertEqual(self.statuses(), {"broken": "failed", "silent": "failed", "fine": "done"})
        self.assertIn("7", self.queue()["tasks"][0]["error"])

    def test_tasks_come_before_spec_iterations_which_stay_capped(self):
        self.cli("task", "urgent")
        self.assertEqual(self.run_loop("active"), ["urgent"] + ["spec"] * 5)

    def test_a_hung_task_times_out_and_the_queue_goes_on(self):
        self.cli("task", "hang")
        self.cli("task", "fine")
        self.run_loop(RALPH_TASK_TIMEOUT="5")
        self.assertEqual(self.statuses(), {"hang": "failed", "fine": "done"})

    def test_interrupted_task_is_run_again_after_restart(self):
        self.cli("task", "again")
        self.cli("next")
        self.assertEqual(self.run_loop(), ["again"])
        self.assertEqual(self.statuses(), {"again": "done"})


if __name__ == "__main__":
    unittest.main()
