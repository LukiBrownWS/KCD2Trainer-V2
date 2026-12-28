"""Tests of the Ralph task queue (scripts/ralph.py) and of the runner loop that drains it."""
import contextlib
import importlib.util
import io
import json
import os
import shutil
import subprocess
import sys
import tempfile
import time
import types
import unittest
from unittest import mock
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
        # No RALPH_* from the shell that runs the tests: inside a runner session they would leak in
        # (RALPH_SPEC_ITERATIONS=0, RALPH_VERIFY, ...) and change what the loop under test does.
        inherited = {k: v for k, v in os.environ.items() if not k.upper().startswith("RALPH_")}
        self.env = dict(inherited, RALPH_HOME=self.home.as_posix(), PYTHONIOENCODING="utf-8")

    def tearDown(self):
        for _ in range(50):  # a killed runner lets go of its files a moment later
            try:
                return self.tmp.cleanup()
            except OSError:
                time.sleep(0.2)

    def cli(self, *args, check=True, answer=""):
        """Runs the CLI; `answer` is what the owner types at a confirmation (nothing = end of input)."""
        p = subprocess.run([sys.executable, str(CLI), *args], cwd=self.root, env=self.env,
                           capture_output=True, encoding="utf-8", input=answer)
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


def load_cli_module():
    """scripts/ralph.py imported in-process, for the tests that need to act inside a confirmation."""
    spec = importlib.util.spec_from_file_location("ralph_cli", CLI)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


class Delete(Base):
    """ralph delete / ralph clear-failed: only finished tasks leave the queue; reports and Git stay."""

    def seed(self, *states):
        """Tasks t1, t2, ... in the given states, each with a report, a verify log and a prompt on disk."""
        for i in range(len(states)):
            self.cli("task", f"t{i + 1}")
        data = self.queue()
        for task, state in zip(data["tasks"], states):
            task["status"] = state
            report = self.home / "reports" / f"{task['id']}.md"
            report.parent.mkdir(parents=True, exist_ok=True)
            report.write_text(f"STATUS: x\nraport {task['id']}\n", encoding="utf-8")
            (self.home / "reports" / f"{task['id']}.verify.log").write_text("log\n", encoding="utf-8")
            (self.home / "tasks").mkdir(exist_ok=True)
            (self.home / "tasks" / f"{task['id']}.prompt.md").write_text("prompt\n", encoding="utf-8")
            task["report"] = report.as_posix()
        (self.home / "queue.json").write_text(json.dumps(data, ensure_ascii=False, indent=2), encoding="utf-8")

    def raw(self):
        return (self.home / "queue.json").read_bytes()

    def files_on_disk(self):
        return sorted(p.relative_to(self.home).as_posix() for p in self.home.rglob("*")
                      if p.is_file() and p.parent.name in ("reports", "tasks"))

    def test_a_confirmed_delete_removes_a_done_and_a_failed_task(self):
        self.seed("done", "failed")
        out = self.cli("delete", "1", answer="t\n").stdout
        self.assertIn("Usunięto zadanie 1", out)
        self.assertEqual(self.statuses(), {"t2": "failed"})
        self.cli("delete", "2", answer="tak\n")
        self.assertEqual(self.queue()["tasks"], [])
        self.assertNotIn("t1", self.cli("tasks").stdout)

    def test_yes_skips_the_confirmation(self):
        self.seed("failed", "done")
        self.cli("delete", "--yes", "1")
        self.cli("delete", "-y", "2")
        self.assertEqual(self.queue()["tasks"], [])

    def test_without_a_clear_yes_nothing_is_deleted(self):
        self.seed("failed")
        before = self.raw()
        for answer in ("", "\n", "n\n", "nie\n", "yes please\n", "tt\n"):
            p = self.cli("delete", "1", check=False, answer=answer)
            self.assertNotEqual(p.returncode, 0, answer)
            self.assertIn("nic nie usunięto", p.stderr)
            self.assertEqual(self.raw(), before, answer)

    def test_a_task_in_progress_is_never_deleted_not_even_with_yes(self):
        self.seed("running")
        before = self.raw()
        p = self.cli("delete", "1", "--yes", check=False, answer="t\n")
        self.assertNotEqual(p.returncode, 0)
        self.assertIn("w toku", p.stderr)
        self.assertEqual(self.raw(), before)

    def test_pending_and_cancelled_tasks_are_not_deletable(self):
        self.seed("pending", "cancelled")
        before = self.raw()
        for task_id in ("1", "2"):
            p = self.cli("delete", task_id, "--yes", check=False)
            self.assertNotEqual(p.returncode, 0)
            self.assertIn("usuwać można tylko", p.stderr)
        self.assertIn("ralph cancel", self.cli("delete", "1", check=False).stderr)
        self.assertEqual(self.raw(), before)

    def test_an_unknown_id_fails_and_changes_nothing(self):
        self.seed("failed")
        before = self.raw()
        p = self.cli("delete", "9", "--yes", check=False)
        self.assertNotEqual(p.returncode, 0)
        self.assertIn("nie ma zadania 9", p.stderr)
        self.assertEqual(self.raw(), before)

    def test_delete_touches_only_its_task_and_keeps_reports_and_the_id_counter(self):
        self.seed("done", "failed", "done", "pending")
        files = self.files_on_disk()
        before = self.queue()
        self.cli("delete", "2", "--yes")
        after = self.queue()
        self.assertEqual(after["tasks"], [t for t in before["tasks"] if t["id"] != 2])
        self.assertEqual((after["next_id"], after["paused"]), (before["next_id"], before["paused"]))
        self.assertEqual(self.files_on_disk(), files)  # reports, verify logs and prompts all still there
        self.cli("task", "new")
        self.assertEqual(self.queue()["tasks"][-1]["id"], 5)  # an id is never handed out twice
        self.assertFalse((self.home / "queue.json.tmp").exists())

    def test_clear_failed_removes_only_failed_tasks_after_confirmation(self):
        self.seed("done", "failed", "running", "pending", "failed", "cancelled")
        files = self.files_on_disk()
        out = self.cli("clear-failed", answer="t\n").stdout
        self.assertIn("Usunięto 2", out)
        self.assertEqual(self.statuses(), {"t1": "done", "t3": "running", "t4": "pending", "t6": "cancelled"})
        self.assertEqual(self.queue()["next_id"], 7)
        self.assertEqual(self.files_on_disk(), files)

    def test_clear_failed_lists_what_it_will_remove_and_declines_without_a_yes(self):
        self.seed("failed", "done", "failed")
        before = self.raw()
        p = self.cli("clear-failed", check=False, answer="n\n")
        self.assertNotEqual(p.returncode, 0)
        self.assertIn("t1", p.stdout)
        self.assertIn("t3", p.stdout)
        self.assertNotIn("t2", p.stdout)
        self.assertEqual(self.raw(), before)
        self.assertEqual(self.cli("clear-failed", check=False).returncode, 1)  # end of input = no
        self.assertEqual(self.raw(), before)
        self.cli("clear-failed", "--yes")
        self.assertEqual(self.statuses(), {"t2": "done"})

    def test_clear_failed_with_nothing_failed_does_not_ask_or_write(self):
        self.seed("done", "running")
        before = self.raw()
        out = self.cli("clear-failed").stdout
        self.assertIn("Brak zadań z błędem", out)
        self.assertEqual(self.raw(), before)

    def test_help_lists_the_new_commands(self):
        out = self.cli("--help").stdout
        self.assertIn("delete", out)
        self.assertIn("clear-failed", out)

    def test_help_describes_every_command_of_the_owner(self):
        out = self.cli("--help").stdout
        for name in ("task", "tasks", "status", "pause", "resume", "cancel", "delete", "clear-failed"):
            described = [line for line in out.splitlines() if line.startswith(f"    {name} ")
                         and line[4 + len(name):].strip()]
            self.assertTrue(described, f"`ralph --help` gives no description of {name}")
        self.assertIn("numer zadania", self.cli("delete", "--help").stdout)
        self.assertIn("numer zadania", self.cli("cancel", "--help").stdout)

    def test_deletes_and_adds_in_parallel_lose_nothing(self):
        self.seed(*["failed"] * 6)
        procs = [subprocess.Popen([sys.executable, str(CLI), "delete", str(i), "--yes"], env=self.env,
                                  stdout=subprocess.DEVNULL) for i in range(1, 7)]
        procs += [subprocess.Popen([sys.executable, str(CLI), "task", f"n{i}"], env=self.env,
                                   stdout=subprocess.DEVNULL) for i in range(10)]
        self.assertEqual([p.wait() for p in procs], [0] * 16)
        tasks = self.queue()["tasks"]
        self.assertEqual(sorted(t["id"] for t in tasks), list(range(7, 17)))

    def in_process(self):
        cli = load_cli_module()
        previous = os.environ.get("RALPH_HOME")
        os.environ["RALPH_HOME"] = self.home.as_posix()
        self.addCleanup(lambda: os.environ.pop("RALPH_HOME") if previous is None
                        else os.environ.__setitem__("RALPH_HOME", previous))
        return cli

    def test_state_is_checked_again_after_the_confirmation_and_the_lock_is_not_held_meanwhile(self):
        self.seed("failed", "failed")
        cli = self.in_process()

        def owner_types_yes_while_the_queue_moves_on(question, assume_yes):
            with cli.queue() as data:  # would time out if the prompt held the queue lock
                data["tasks"][0]["status"] = "running"
                data["tasks"].append({**data["tasks"][1], "id": 3, "text": "late", "status": "failed"})
            return True

        cli.confirm = owner_types_yes_while_the_queue_moves_on
        with self.assertRaises(SystemExit) as refused, contextlib.redirect_stdout(io.StringIO()):
            cli.cmd_delete(types.SimpleNamespace(id=1, yes=False))
        self.assertIn("w toku", str(refused.exception))
        self.assertEqual(self.statuses(), {"t1": "running", "t2": "failed", "late": "failed"})

    def test_clear_failed_removes_only_the_tasks_the_owner_was_shown(self):
        self.seed("failed", "done")
        cli = self.in_process()

        def a_task_fails_while_the_owner_decides(question, assume_yes):
            with cli.queue() as data:
                data["tasks"].append({**data["tasks"][0], "id": 3, "text": "late", "status": "failed"})
            return True

        cli.confirm = a_task_fails_while_the_owner_decides
        with contextlib.redirect_stdout(io.StringIO()):
            cli.cmd_clear_failed(types.SimpleNamespace(yes=False))
        self.assertEqual(self.statuses(), {"t2": "done", "late": "failed"})

    def test_a_failed_write_leaves_the_queue_file_as_it_was(self):
        self.seed("failed", "done")
        before = self.raw()
        cli = self.in_process()

        def disk_full(source, target):
            raise OSError("disk full")

        cli.replace = disk_full
        with self.assertRaises(OSError), contextlib.redirect_stdout(io.StringIO()):
            cli.cmd_delete(types.SimpleNamespace(id=1, yes=True))
        self.assertEqual(self.raw(), before)
        self.cli("delete", "1", "--yes")  # the lock was released
        self.assertEqual(self.statuses(), {"t2": "done"})


class GitSafety(Base):
    """A hung or failing git must neither wedge the runner nor turn into a false "done"."""

    def setUp(self):
        super().setUp()
        self.ralph = load_cli_module()
        patcher = mock.patch.dict(os.environ, {"RALPH_HOME": self.home.as_posix()})
        patcher.start()
        self.addCleanup(patcher.stop)
        os.environ.pop("RALPH_VERIFY", None)

    def running_task(self):
        self.cli("task", "a")
        self.cli("next")
        report = self.ralph.report_path(1)
        report.parent.mkdir(parents=True, exist_ok=True)
        report.write_text("STATUS: done\nok\n", encoding="utf-8")

    def finish(self):
        with contextlib.redirect_stdout(io.StringIO()):
            self.ralph.cmd_finish(types.SimpleNamespace(id=1, exit=0, head="HEAD"))
        return self.ralph.load()["tasks"][0]

    def test_git_success_returns_its_output(self):
        self.assertTrue(self.ralph.git_checked("--version").startswith("git version"))

    def test_a_non_zero_git_exit_is_an_explicit_error(self):
        with self.assertRaises(self.ralph.GitError) as caught:
            self.ralph.git_checked("no-such-command")
        self.assertIn("no-such-command", caught.exception.command)

    def test_a_timeout_is_an_error_not_an_empty_result(self):
        with mock.patch.object(self.ralph, "run_capture", return_value=(self.ralph.TIMED_OUT, "")):
            with self.assertRaises(self.ralph.GitError):
                self.ralph.git_checked("log")

    def test_a_timeout_kills_the_child_of_the_hung_command(self):
        marker = self.root / "late.txt"
        grandchild = f"import time; time.sleep(4); open(r'{marker}', 'w').close()"
        parent = f"import subprocess, sys, time; subprocess.Popen([sys.executable, '-c', {grandchild!r}]); time.sleep(60)"
        started = time.time()
        code, _ = self.ralph.run_capture([sys.executable, "-c", parent], 2)
        self.assertEqual(code, self.ralph.TIMED_OUT)
        self.assertLess(time.time() - started, 15)
        time.sleep(5)
        self.assertFalse(marker.exists())

    def test_a_git_failure_in_finish_records_failed_and_leaves_the_queue_usable(self):
        self.running_task()
        data = self.ralph.load()
        data["tasks"][0]["base"] = "0" * 40  # git cannot read this range
        (self.home / "queue.json").write_text(json.dumps(data), encoding="utf-8")
        task = self.finish()
        self.assertEqual(task["status"], "failed")
        self.assertIn("nie udało się zweryfikować", task["error"])
        json.loads((self.home / "queue.json").read_text(encoding="utf-8"))
        self.cli("task", "b")  # the queue lock was released

    def test_a_fully_verified_task_is_done(self):
        self.running_task()
        data = self.ralph.load()
        data["tasks"][0]["base"] = ""
        (self.home / "queue.json").write_text(json.dumps(data), encoding="utf-8")
        with mock.patch.object(Path, "cwd", return_value=self.root):
            self.assertEqual(self.finish()["status"], "done")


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

    def test_the_task_the_runner_is_executing_cannot_be_deleted_or_cleared(self):
        self.cli("task", "slow")
        runner = self.start_loop()
        self.wait_for("slow")  # the runner has claimed it: a real running task, not one set by hand
        self.assertEqual(self.statuses(), {"slow": "running"})
        refused = self.cli("delete", "1", "--yes", check=False)
        self.assertNotEqual(refused.returncode, 0)
        self.assertIn("w toku", refused.stderr)
        self.cli("clear-failed", "--yes")  # nothing failed yet: nothing to remove, and the runner's task stays
        self.assertEqual(self.statuses(), {"slow": "running"})
        out = runner.communicate(timeout=120)[0]
        self.assertEqual(runner.returncode, 0, out)  # the runner was not disturbed and finished the task
        self.assertEqual(self.statuses(), {"slow": "done"})
        self.assertEqual(self.log(), ["slow", "late"])

    def test_reports_of_tasks_finished_by_the_runner_survive_clear_failed_and_delete(self):
        self.init_repo()
        self.cli("task", "dirty")  # fails: leaves an uncommitted file, yet its report exists
        self.cli("task", "fine")
        self.run_loop()
        self.assertEqual(self.statuses(), {"dirty": "failed", "fine": "done"})
        reports = {i: (self.home / "reports" / f"{i}.md").read_text(encoding="utf-8") for i in (1, 2)}
        self.cli("clear-failed", answer="t\n")
        self.assertEqual(self.statuses(), {"fine": "done"})
        self.cli("delete", "2", "--yes")
        self.assertEqual(self.queue()["tasks"], [])
        for i, text in reports.items():
            self.assertEqual((self.home / "reports" / f"{i}.md").read_text(encoding="utf-8"), text)
        self.cli("task", "again")  # a deleted task's id is not reused, so its report is never mistaken
        self.assertEqual(self.queue()["tasks"][0]["id"], 3)

    def test_interrupted_task_is_run_again_after_restart(self):
        self.cli("task", "again")
        self.cli("next")
        self.assertEqual(self.run_loop(), ["again"])
        self.assertEqual(self.statuses(), {"again": "done"})


if __name__ == "__main__":
    unittest.main()
