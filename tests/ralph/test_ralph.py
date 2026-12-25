"""Tests of the Ralph task queue (scripts/ralph.py) and of the runner loop that drains it."""
import json
import os
import shutil
import subprocess
import sys
import tempfile
import time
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
if [ "$task" = hang ]; then (sleep 8; echo late >> "$FAKE_LOG") & sleep 60; fi
if [ "$task" = slow ]; then sleep 6; echo late >> "$FAKE_LOG"; fi
if [ "$task" = dirty ]; then echo x > leftover.txt; fi
if [ "$task" = commits ]; then echo x > made.txt; git add made.txt; git commit -qm made; fi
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
        for _ in range(50):  # a killed runner lets go of its files a moment later
            try:
                return self.tmp.cleanup()
            except OSError:
                time.sleep(0.2)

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

    def test_parallel_claims_never_hand_out_a_task_twice(self):
        for i in range(8):
            self.cli("task", f"t{i}")
        procs = [subprocess.Popen([sys.executable, str(CLI), "next"], env=self.env, stdout=subprocess.PIPE,
                                  encoding="utf-8") for _ in range(12)]
        claimed = [p.communicate()[0].strip() for p in procs]
        self.assertEqual(sorted(int(c) for c in claimed if c), list(range(1, 9)))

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
    def start_loop(self, spec_status="closed", **env):
        spec = self.root / "spec.md"
        spec.write_text(f"---\nstatus: {spec_status}\n---\nbody\n", encoding="utf-8")
        fake = self.root / "bin"
        fake.mkdir(exist_ok=True)
        (fake / "claude").write_text(FAKE_CLAUDE, encoding="utf-8", newline="\n")
        e = dict(self.env, FAKE_LOG=(self.root / "order.log").as_posix(), FAKE_CLI=CLI.as_posix(),
                 RALPH_EXIT_WHEN_IDLE="1", RALPH_QUEUE=CLI.as_posix(), MSYS2_PATH_TYPE="inherit",
                 MSYSTEM="UCRT64", **env)
        # MSYS2's own cygpath (Git's maps /tmp elsewhere), and never fall through to a real claude
        script = ('d="$(/usr/bin/cygpath -u "$1")"; chmod +x "$d/claude"; export PATH="$d:/usr/bin:$PATH"; '
                  '[ "$(command -v claude)" = "$d/claude" ] || exit 99; exec bash "$2" "$3" "$4" claude ""')
        return subprocess.Popen([BASH, "-c", script, "x", fake.as_posix(), (SCRIPTS / "ralph-loop.sh").as_posix(),
                                 spec.as_posix(), self.root.as_posix()], env=e, stdout=subprocess.PIPE,
                                stderr=subprocess.STDOUT, encoding="utf-8", errors="replace")

    def log(self):
        path = self.root / "order.log"
        return path.read_text(encoding="utf-8").split("\n")[:-1] if path.exists() else []

    def run_loop(self, spec_status="closed", **env):
        p = self.start_loop(spec_status, **env)
        out = p.communicate(timeout=180)[0]
        self.assertEqual(p.returncode, 0, out)
        return self.log()

    def wait_for(self, entry):
        for _ in range(300):
            if entry in self.log():
                return
            time.sleep(0.2)
        self.fail(f"{entry} never ran")

    def init_repo(self):
        self.git = shutil.which("git")
        for args in (["init", "-q"], ["config", "user.name", "t"], ["config", "user.email", "t@t"]):
            subprocess.run([self.git, *args], cwd=self.root, check=True)
        (self.root / ".gitignore").write_text(".ralph/\nbin/\norder.log\nspec.md\n", encoding="utf-8")
        subprocess.run([self.git, "add", ".gitignore"], cwd=self.root, check=True)
        subprocess.run([self.git, "commit", "-qm", "init"], cwd=self.root, check=True)

    def test_a_second_runner_is_refused_and_nothing_runs_twice(self):
        self.cli("task", "slow")
        first = self.start_loop()
        self.wait_for("slow")
        second = self.start_loop()
        out = second.communicate(timeout=60)[0]
        self.assertNotEqual(second.returncode, 0, out)
        self.assertNotEqual(self.cli("recover", check=False).returncode, 0)
        self.assertIn("działa", self.cli("status").stdout)
        first.communicate(timeout=120)
        self.assertEqual(self.log(), ["slow", "late"])
        self.assertEqual(self.statuses(), {"slow": "done"})

    def test_killing_the_runner_kills_its_agent_and_the_task_runs_once_more(self):
        self.cli("task", "slow")
        first = self.start_loop()
        self.wait_for("slow")
        first.kill()
        first.wait()
        for child in (self.home / "runner.pid").read_text().split():
            subprocess.run(["taskkill", "/F", "/PID", child], capture_output=True)  # the guard itself
        time.sleep(9)
        self.assertEqual(self.log(), ["slow"])  # the orphan never got to write "late"
        self.assertIn("nie działa", self.cli("status").stdout)
        self.assertEqual(self.run_loop(), ["slow", "slow", "late"])
        self.assertEqual(self.queue()["tasks"][0]["attempts"], 2)

    def test_uncommitted_leftovers_are_not_done(self):
        self.init_repo()
        self.cli("task", "dirty")
        self.run_loop()
        self.assertEqual(self.statuses(), {"dirty": "failed"})
        self.assertIn("leftover.txt", self.queue()["tasks"][0]["error"])

    def test_the_runner_runs_the_tests_itself_after_a_commit(self):
        self.init_repo()
        self.cli("task", "commits")
        self.run_loop(RALPH_VERIFY="echo verifying; exit 1")
        t = self.queue()["tasks"][0]
        self.assertEqual(t["status"], "failed")
        self.assertIn("testy runnera", t["error"])
        self.assertEqual(len(t["commits"]), 1)

    def test_passing_runner_tests_are_recorded(self):
        self.init_repo()
        self.cli("task", "commits")
        self.run_loop(RALPH_VERIFY="exit 0")
        t = self.queue()["tasks"][0]
        self.assertEqual((t["status"], t["verified"]), ("done", "testy runnera: OK"))

    def test_spec_iterations_can_be_switched_off(self):
        self.cli("task", "only")
        self.assertEqual(self.run_loop("active", RALPH_SPEC_ITERATIONS="0"), ["only"])

    def test_the_agent_named_by_ralph_claude_is_used_whatever_path_says(self):
        other = self.root / "other-agent"
        other.write_text('#!/bin/sh\ncat > /dev/null\necho other >> "$FAKE_LOG"\n', encoding="utf-8", newline="\n")
        self.cli("task", "a")
        self.assertEqual(self.run_loop(RALPH_CLAUDE=other.as_posix()), ["other"])

    def test_timeout_kills_the_whole_agent_tree(self):
        self.cli("task", "hang")
        self.run_loop(RALPH_TASK_TIMEOUT="4")
        time.sleep(9)
        self.assertEqual(self.log(), ["hang"])
        self.assertEqual(self.statuses(), {"hang": "failed"})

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

    def test_interrupted_task_is_run_again_after_restart(self):
        self.cli("task", "again")
        self.cli("next")
        self.assertEqual(self.run_loop(), ["again"])
        self.assertEqual(self.statuses(), {"again": "done"})


if __name__ == "__main__":
    unittest.main()
