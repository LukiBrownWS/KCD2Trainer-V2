#!/usr/bin/env python3
"""Persistent task queue of the Ralph runner: the owner's CLI and the runner's next/finish/recover.

State lives in <main repository>/.ralph (RALPH_HOME overrides it), shared by every worktree.
"""
import argparse
import ctypes
import json
import msvcrt
import os
import secrets
import subprocess
import sys
import time
from ctypes import wintypes
from contextlib import contextmanager
from datetime import datetime
from pathlib import Path

PRIORITIES = ("high", "normal", "low")
NOTHING_TO_DO = 3
TIMED_OUT = 124
STATUS_PL = {"pending": "oczekuje", "running": "w toku", "done": "wykonane", "failed": "błąd",
             "cancelled": "anulowane"}
DELETABLE = ("done", "failed")  # what `delete` may remove; never a running task
YES = ("t", "tak", "y", "yes")


def home():
    if os.environ.get("RALPH_HOME"):
        return Path(os.environ["RALPH_HOME"])
    root = Path(__file__).resolve().parent.parent
    dotgit = root / ".git"
    if dotgit.is_file():  # linked worktree: "gitdir: <main>/.git/worktrees/<name>"
        root = Path(dotgit.read_text(encoding="utf-8").split(":", 1)[1].strip()).parent.parent.parent
    return root / ".ralph"


def now():
    return datetime.now().isoformat(timespec="seconds")


def replace(source, target):
    for attempt in range(100):  # Windows refuses while a reader has the target open
        try:
            os.replace(source, target)
            return
        except PermissionError:
            if attempt == 99:
                raise
            time.sleep(0.02)


def load():
    path = home() / "queue.json"
    if not path.exists():
        return {"next_id": 1, "paused": False, "tasks": []}
    try:
        return json.loads(path.read_text(encoding="utf-8"))
    except ValueError as error:
        raise SystemExit(f"ralph: uszkodzona kolejka {path} ({error}); nic nie zapisano")


def try_lock(path):
    """An OS lock on the file, released by Windows when its holder dies. None while someone else has it."""
    handle = os.open(path, os.O_RDWR | os.O_CREAT)
    try:
        msvcrt.locking(handle, msvcrt.LK_NBLCK, 1)
    except OSError:
        os.close(handle)
        return None
    return handle


def unlock(handle):
    os.lseek(handle, 0, os.SEEK_SET)
    msvcrt.locking(handle, msvcrt.LK_UNLCK, 1)
    os.close(handle)


@contextmanager
def queue():
    """Read-modify-write under an OS lock, saved atomically."""
    directory = home()
    directory.mkdir(parents=True, exist_ok=True)
    deadline = time.time() + 30
    while (handle := try_lock(directory / "queue.lock")) is None:
        if time.time() > deadline:
            raise SystemExit("ralph: kolejka zablokowana przez inny proces")
        time.sleep(0.05)
    try:
        data = load()
        yield data
        temporary = directory / "queue.json.tmp"
        with open(temporary, "w", encoding="utf-8") as out:
            json.dump(data, out, ensure_ascii=False, indent=2)
            out.flush()
            os.fsync(out.fileno())
        replace(temporary, directory / "queue.json")
    finally:
        unlock(handle)


def runner_alive():
    if not (home() / "runner.lock").exists():
        return False
    handle = try_lock(home() / "runner.lock")
    if handle is None:
        return True
    unlock(handle)
    return False


def only_the_runner():
    """next, finish and recover belong to the live runner; by hand they would take or requeue its task."""
    if not runner_alive():
        return
    if os.environ.get("RALPH_RUNNER") != (home() / "runner.token").read_text(encoding="utf-8"):
        raise SystemExit("ralph: runner działa; to polecenie należy do niego")


class _Limits(ctypes.Structure):  # JOBOBJECT_EXTENDED_LIMIT_INFORMATION
    _fields_ = [("process_time", ctypes.c_int64), ("job_time", ctypes.c_int64), ("flags", wintypes.DWORD),
                ("min_set", ctypes.c_size_t), ("max_set", ctypes.c_size_t), ("active", wintypes.DWORD),
                ("affinity", ctypes.c_size_t), ("priority", wintypes.DWORD), ("scheduling", wintypes.DWORD),
                ("io", ctypes.c_uint64 * 6), ("process_memory", ctypes.c_size_t),
                ("job_memory", ctypes.c_size_t), ("peak_process", ctypes.c_size_t), ("peak_job", ctypes.c_size_t)]


def kill_on_close_job():
    """A job object whose processes all die when its last handle closes, with its owner at the latest."""
    api = ctypes.WinDLL("kernel32", use_last_error=True)
    api.CreateJobObjectW.restype = wintypes.HANDLE
    api.AssignProcessToJobObject.argtypes = [wintypes.HANDLE, wintypes.HANDLE]
    api.TerminateJobObject.argtypes = [wintypes.HANDLE, wintypes.UINT]
    api.SetInformationJobObject.argtypes = [wintypes.HANDLE, ctypes.c_int, ctypes.c_void_p, wintypes.DWORD]
    job = api.CreateJobObjectW(None, None)
    limits = _Limits(flags=0x2000)  # JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE
    if not job or not api.SetInformationJobObject(job, 9, ctypes.byref(limits), ctypes.sizeof(limits)):
        raise OSError(ctypes.get_last_error(), "job object")
    return api, job


def run_bounded(command, timeout, **options):
    """Runs the command in its own job: a timeout, or our death, takes its whole process tree."""
    api, job = kill_on_close_job()
    child = subprocess.Popen(command, **options)
    if not api.AssignProcessToJobObject(job, int(child._handle)):
        child.kill()
        raise OSError(ctypes.get_last_error(), "cannot put the child into its job object")
    try:
        return child.wait(timeout or None)
    except subprocess.TimeoutExpired:
        api.TerminateJobObject(job, TIMED_OUT)
        child.wait()
        return TIMED_OUT


def run_capture(command, timeout):
    """Like run_bounded, but captures stdout and returns it. On timeout the whole process tree is
    terminated through the job object (no orphaned child can keep running), and TIMED_OUT is returned
    as the code. Used for the short git reads below so one of them can never wedge the runner."""
    api, job = kill_on_close_job()
    child = subprocess.Popen(command, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL,
                             encoding="utf-8", errors="replace")
    if not api.AssignProcessToJobObject(job, int(child._handle)):
        child.kill()
        raise OSError(ctypes.get_last_error(), "cannot put the child into its job object")
    try:
        out, _ = child.communicate(timeout=timeout or None)
    except subprocess.TimeoutExpired:
        api.TerminateJobObject(job, TIMED_OUT)
        out, _ = child.communicate()
        return TIMED_OUT, out or ""
    return child.returncode, out or ""


def cmd_guard(args):
    """--runner: the only runner of this queue, for as long as it lives. Otherwise: one bounded agent run."""
    command = args.argv[1:] if args.argv[:1] == ["--"] else args.argv
    if not args.runner:
        raise SystemExit(run_bounded(command, args.timeout))
    directory = home()
    directory.mkdir(parents=True, exist_ok=True)
    for _ in range(10):  # "status" holds the lock for an instant
        handle = try_lock(directory / "runner.lock")
        if handle is not None:
            break
        time.sleep(0.2)
    else:
        raise SystemExit("ralph: inny runner już działa na tej kolejce")
    token = secrets.token_hex(16)
    (directory / "runner.token").write_text(token, encoding="utf-8")
    (directory / "runner.pid").write_text(str(os.getpid()), encoding="utf-8")
    raise SystemExit(run_bounded(command, 0, env=dict(os.environ, RALPH_RUNNER=token)))


def find(data, task_id):
    for task in data["tasks"]:
        if task["id"] == task_id:
            return task
    raise SystemExit(f"ralph: nie ma zadania {task_id}")


class GitError(Exception):
    """A git command that could not be run cleanly: a timeout, a non-zero exit, or it would not start.
    Carries the command and the reason so a caller can record exactly what failed - never a silent "" that
    would read as an empty result (e.g. "no commits")."""
    def __init__(self, args, reason):
        super().__init__(reason)
        self.command = "git " + " ".join(str(a) for a in args)
        self.reason = reason


def git_timeout():
    try:
        return max(1, int(os.environ.get("RALPH_GIT_TIMEOUT", "30")))
    except ValueError:
        return 30


def run_git(args, timeout=None):
    """Runs git bounded by git_timeout() in its own kill-on-close job, so a hung git (and any child it
    spawned, e.g. a pager or a credential helper) is terminated instead of wedging the runner forever.
    Returns (returncode, stdout); the code is TIMED_OUT when the timeout fired."""
    try:
        return run_capture(["git", *args], timeout if timeout is not None else git_timeout())
    except OSError as error:
        raise GitError(args, f"nie można uruchomić git ({error})")


def git(*args):
    """Best-effort read for non-critical callers: bounded, and "" on any failure. Never raises, never hangs.
    Not for a decision that must tell a real error apart from genuinely empty output - use git_checked."""
    try:
        code, out = run_git(args)
    except GitError:
        return ""
    return out.strip() if code == 0 else ""


def git_checked(*args):
    """Strict read: the stripped stdout on success; raises GitError on a timeout or a non-zero exit. A git
    failure is therefore never mistaken for an empty result, so cmd_finish cannot turn it into a false done."""
    code, out = run_git(args)
    if code == TIMED_OUT:
        raise GitError(args, f"git nie odpowiedział w {git_timeout()} s")
    if code != 0:
        raise GitError(args, f"git zakończył się kodem {code}")
    return out.strip()


def cmd_task(args):
    text = " ".join(args.text).strip()
    if not text:
        raise SystemExit("ralph: puste zadanie")
    with queue() as data:
        task = {"id": data["next_id"], "text": text, "priority": args.priority, "added": now(),
                "status": "pending", "result": "", "error": "", "report": "", "commits": [], "files": [],
                "base": "", "dirty": [], "verified": "", "started": "", "finished": "", "attempts": 0}
        data["next_id"] += 1
        data["tasks"].append(task)
    print(f"Dodano zadanie {task['id']} (priorytet: {task['priority']})")


def cmd_tasks(args):
    tasks = load()["tasks"]
    if not tasks:
        print("Brak zadań.")
    for task in tasks:
        first = task["text"].splitlines()[0]
        print(f"{task['id']:>3}  {STATUS_PL[task['status']]:<10} {task['priority']:<6} {task['added']}  {first[:90]}")
        if task["error"]:
            print(f"     błąd: {task['error']}")
        if task.get("verified"):
            print(f"     {task['verified']}")
        if task["commits"]:
            print(f"     commity: {' '.join(task['commits'])}")
        if task["report"]:
            print(f"     raport: {task['report']}")


def cmd_status(args):
    data = load()
    alive = runner_alive()
    try:
        activity = (home() / "activity").read_text(encoding="utf-8").strip()
    except OSError:
        activity = ""
    print(f"Runner: {'działa - ' + activity if alive else 'nie działa'}")
    print(f"Kolejka: {'wstrzymana (ralph resume)' if data['paused'] else 'aktywna'}")
    counts = [f"{name} {sum(t['status'] == key for t in data['tasks'])}" for key, name in STATUS_PL.items()]
    print("Zadania: " + ", ".join(counts))
    for task in data["tasks"]:
        if task["status"] == "running":
            print(f"W toku: {task['id']}  {task['text'].splitlines()[0][:90]}")


def set_paused(value):
    with queue() as data:
        data["paused"] = value
    print("Wstrzymano pobieranie nowych zadań." if value else "Wznowiono pobieranie zadań.")


def cmd_cancel(args):
    with queue() as data:
        task = find(data, args.id)
        if task["status"] != "pending":
            raise SystemExit(f"ralph: zadanie {args.id} ma stan „{STATUS_PL[task['status']]}”; "
                             "anulować można tylko oczekujące")
        task["status"] = "cancelled"
        task["finished"] = now()
    print(f"Anulowano zadanie {args.id}")


def report_path(task_id):
    return home() / "reports" / f"{task_id}.md"


def confirm(question, assume_yes):
    """Asks the owner. Only an explicit yes counts; no answer at all (closed stdin) is a no."""
    if assume_yes:
        return True
    print(f"{question} [t/N] ", end="", flush=True)
    answer = sys.stdin.readline() if sys.stdin else ""
    if not (sys.stdin and sys.stdin.isatty() and answer.endswith("\n")):
        print()  # a terminal echoed the owner's Enter; a pipe or a closed input did not
    return answer.strip().lower() in YES


def one_line(task):
    return f"{task['id']:>3}  {STATUS_PL[task['status']]:<10} {task['text'].splitlines()[0][:80]}"


def refuse_unless_deletable(task):
    """Only finished tasks leave the queue: a running one belongs to the runner, a pending one is cancelled."""
    if task["status"] in DELETABLE:
        return
    hint = f"; oczekujące anuluje się: ralph cancel {task['id']}" if task["status"] == "pending" else ""
    raise SystemExit(f"ralph: zadanie {task['id']} ma stan „{STATUS_PL[task['status']]}”; "
                     f"usuwać można tylko wykonane i zakończone błędem{hint}")


def kept_on_disk():
    return f"Raporty ({home() / 'reports'}) i polecenia ({home() / 'tasks'}) zostają na dysku; historia Git bez zmian."


def cmd_delete(args):
    """Removes one finished task's entry from the queue. Nothing else is touched."""
    task = find(load(), args.id)
    refuse_unless_deletable(task)
    print(one_line(task))
    if not confirm(f"Usunąć zadanie {args.id} z kolejki?", args.yes):
        raise SystemExit("ralph: przerwano; nic nie usunięto")
    with queue() as data:  # not held while asking; whatever happened meanwhile is checked again here
        task = find(data, args.id)
        refuse_unless_deletable(task)
        data["tasks"] = [t for t in data["tasks"] if t["id"] != args.id]
    print(f"Usunięto zadanie {args.id} z kolejki. {kept_on_disk()}")


def cmd_clear_failed(args):
    """Removes every task that ended in an error - exactly the ones listed to the owner."""
    failed = [t for t in load()["tasks"] if t["status"] == "failed"]
    if not failed:
        print("Brak zadań z błędem.")
        return
    for task in failed:
        print(one_line(task))
    if not confirm(f"Usunąć wszystkie zadania z błędem z kolejki (razem {len(failed)})?", args.yes):
        raise SystemExit("ralph: przerwano; nic nie usunięto")
    shown = {t["id"] for t in failed}
    with queue() as data:  # a task that failed while the owner decided was never shown, so it stays
        gone = {t["id"] for t in data["tasks"] if t["id"] in shown and t["status"] == "failed"}
        data["tasks"] = [t for t in data["tasks"] if t["id"] not in gone]
    print(f"Usunięto {len(gone)} z kolejki. {kept_on_disk()}")


def cmd_next(args):
    """Claims the next task, writes its prompt and prints its id."""
    only_the_runner()
    with queue() as data:
        pending = [t for t in data["tasks"] if t["status"] == "pending"]
        if data["paused"] or not pending:
            raise SystemExit(NOTHING_TO_DO)
        task = min(pending, key=lambda t: (PRIORITIES.index(t["priority"]), t["id"]))
        report = report_path(task["id"])
        report.parent.mkdir(parents=True, exist_ok=True)
        if report.exists():  # of an earlier attempt: must not count for this one
            replace(report, report.with_suffix(f".{task['attempts']}.md"))
        interrupted = ("Poprzednia próba została przerwana: sprawdź git status i historię, nie powielaj "
                       "wykonanej pracy i nie kasuj niezacommitowanych zmian.\n" if task["attempts"] else "")
        prompt = (
            "Jesteś w pętli Ralph. Właściciel projektu zlecił poniższe zadanie przez kolejkę. Wykonaj to zadanie "
            "(nie pracuj nad stanem docelowym specyfikacji): implementacja, testy według CLAUDE.md, build, commit. "
            "Obowiązują zasady CLAUDE.md oraz ograniczenia i granica zakresu ze specyfikacji. Długie polecenia "
            "uruchamiaj na pierwszym planie.\n" + interrupted +
            "Na koniec zapisz raport do pliku poniżej. Pierwsza linia: „STATUS: done” tylko, gdy zadanie jest "
            "wykonane, a build i testy przeszły; inaczej „STATUS: failed”. Dalej po polsku: co zaimplementowano, "
            "zmienione pliki, testy, wynik kompilacji, problemy, commit.\n"
            f"REPORT_FILE: {report.as_posix()}\n"
            f"--- ZADANIE ---\n{task['text']}\n")
        path = home() / "tasks" / f"{task['id']}.prompt.md"
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(prompt, encoding="utf-8")
        task.update(status="running", started=now(), error="", base=git("rev-parse", "HEAD"),
                    dirty=sorted(dirty_files()), attempts=task["attempts"] + 1)
    print(task["id"])


def dirty_files(strict=False):
    """Uncommitted and untracked paths of the work directory (nothing outside a repository). Bounded by
    git_timeout(). Best-effort by default (returns an empty set on a git failure); when strict, a git
    failure raises GitError instead, so cmd_finish does not mistake a broken `git status` for a clean tree."""
    try:
        code, out = run_git(["-c", "core.autocrlf=true", "status", "--porcelain", "--untracked-files=all"])
    except GitError:
        if strict:
            raise
        return set()
    if code == TIMED_OUT:
        if strict:
            raise GitError(["status"], f"git status nie odpowiedział w {git_timeout()} s")
        return set()
    if code:
        if strict:
            raise GitError(["status"], f"git status zakończył się kodem {code}")
        return set()
    return {line[3:] for line in out.splitlines() if not line[3:].startswith(".ralph/")}


def verify(task_id):
    """The runner's own test run (RALPH_VERIFY). Returns the exit code and the log's path."""
    log = home() / "reports" / f"{task_id}.verify.log"
    log.parent.mkdir(parents=True, exist_ok=True)
    with open(log, "wb") as out:
        code = run_bounded([os.environ.get("RALPH_BASH", "bash"), "-c", os.environ["RALPH_VERIFY"]],
                           int(os.environ.get("RALPH_VERIFY_TIMEOUT", "3600")),
                           stdin=subprocess.DEVNULL, stdout=out, stderr=subprocess.STDOUT)
    return code, log.as_posix()


def cmd_finish(args):
    only_the_runner()
    report = report_path(args.id)
    body = report.read_text(encoding="utf-8", errors="replace") if report.exists() else ""
    task = find(load(), args.id)
    if task["status"] != "running":
        return
    # Commits and the changed-file list for the record: best-effort and bounded (never hangs, never raises),
    # because they only annotate the task. The done/failed DECISION below must not rest on these - a git
    # failure here returns "" and would read as "no commits"/"no changes", so the decision re-reads under
    # git_checked and a git failure there becomes a real error, never a false done.
    commits = git("log", "--format=%h", f"{task['base']}..HEAD").split() if task["base"] else []
    files = [f for f in git("diff", "--name-only", task["base"], "HEAD").splitlines() if f] if task["base"] else []
    # --head ends the task's range before HEAD, so commits made after the task are not credited to it.
    end = args.head or "HEAD"
    if end != "HEAD":
        commits = git("log", "--format=%h", f"{task['base']}..{end}").split() if task["base"] else []
        files = [f for f in git("diff", "--name-only", task["base"], end).splitlines() if f] if task["base"] else []
    verified = ""
    if args.exit == TIMED_OUT:
        error = "przekroczony limit czasu zadania"
    elif args.exit != 0:
        error = f"claude zakończył się kodem {args.exit}"
    elif not body:
        error = "brak raportu z realizacji"
    elif body.lstrip("\ufeff").splitlines()[0].strip() != "STATUS: done":
        error = "raport nie potwierdza wykonania (szczegóły w raporcie)"
    else:
        # Verify the repository state strictly: a timeout or a git error must fail the task with a concrete
        # reason, not pass it as done. (ETAP 2: błąd Git nie może dać fałszywego done.)
        error = ""
        try:
            if task["base"]:
                commits = git_checked("log", "--format=%h", f"{task['base']}..{end}").split()
                files = [f for f in git_checked("diff", "--name-only", task["base"], end).splitlines() if f]
                leftovers = sorted(dirty_files(strict=True) - set(task.get("dirty", [])))
            elif any((folder / ".git").exists() for folder in (Path.cwd(), *Path.cwd().parents)):
                # a repository without a recorded base: rev-parse failed at start, nothing can be verified
                leftovers = []
                error = "brak commita bazowego - nie da się zweryfikować zmian zadania"
            else:
                leftovers = []
        except GitError as error_git:
            leftovers = []
            error = f"nie udało się zweryfikować repozytorium ({error_git.command}): {error_git.reason}"
        if not error and leftovers:
            error = "niezacommitowane zmiany po zadaniu: " + ", ".join(leftovers[:10])
        elif not error:
            if not files:
                verified = "testy runnera: nie uruchamiane (brak zmian w plikach)"
            elif not os.environ.get("RALPH_VERIFY"):
                verified = "testy runnera: nie uruchamiane (brak polecenia RALPH_VERIFY)"
            else:
                code, log = verify(args.id)
                if code:
                    error = f"testy runnera nie przeszły (kod {code}), log: {log}"
                verified = f"testy runnera: {'BŁĄD' if code else 'OK'}"
    with queue() as data:
        task = find(data, args.id)
        if task["status"] != "running":
            return
        task.update(status="failed" if error else "done", error=error, finished=now(), commits=commits,
                    files=files, verified=verified, result=body[:4000],
                    report=report.as_posix() if body else "")
    print(f"Zadanie {args.id}: {'błąd - ' + error if error else 'wykonane'}")


def cmd_recover(args):
    """Called by a starting runner: whatever is still 'running' was interrupted."""
    only_the_runner()
    with queue() as data:
        for task in data["tasks"]:
            if task["status"] == "running":
                task.update(status="pending", error="przerwane (restart runnera); wróciło do kolejki")


def main():
    for stream in (sys.stdout, sys.stderr):
        stream.reconfigure(encoding="utf-8", errors="replace")
    parser = argparse.ArgumentParser(prog="ralph", description="Kolejka zadań pętli Ralph")
    commands = parser.add_subparsers(dest="command", required=True)
    task = commands.add_parser("task", help="dodaj zadanie")
    task.add_argument("--priority", choices=PRIORITIES, default="normal")
    task.add_argument("text", nargs="+")
    task.set_defaults(run=cmd_task)
    commands.add_parser("tasks", help="lista zadań").set_defaults(run=cmd_tasks)
    commands.add_parser("status", help="stan runnera i kolejki").set_defaults(run=cmd_status)
    commands.add_parser("pause", help="wstrzymaj pobieranie zadań").set_defaults(run=lambda a: set_paused(True))
    commands.add_parser("resume", help="wznów").set_defaults(run=lambda a: set_paused(False))
    for name, run, what in (("cancel", cmd_cancel, "anuluj oczekujące zadanie"), ("finish", cmd_finish, None)):
        command = commands.add_parser(name, help=what)  # finish belongs to the runner: no help line for it
        command.add_argument("id", type=int, help="numer zadania (ralph tasks)")
        command.set_defaults(run=run)
        if name == "finish":
            command.add_argument("--exit", type=int, default=0)
            command.add_argument("--head", default="HEAD")
    delete = commands.add_parser("delete", help="usuń wykonane lub zakończone błędem zadanie z kolejki "
                                                "(po potwierdzeniu; raporty i Git zostają)")
    delete.add_argument("id", type=int, help="numer zadania (ralph tasks)")
    clear = commands.add_parser("clear-failed", help="usuń z kolejki wszystkie zadania z błędem "
                                                     "(po potwierdzeniu; raporty i Git zostają)")
    for command, run in ((delete, cmd_delete), (clear, cmd_clear_failed)):
        command.add_argument("-y", "--yes", action="store_true", help="bez pytania o potwierdzenie")
        command.set_defaults(run=run)
    guard = commands.add_parser("guard")
    guard.add_argument("--runner", action="store_true")
    guard.add_argument("--timeout", type=int, default=0)
    guard.add_argument("argv", nargs=argparse.REMAINDER)
    guard.set_defaults(run=cmd_guard)
    commands.add_parser("next").set_defaults(run=cmd_next)
    commands.add_parser("recover").set_defaults(run=cmd_recover)
    args = parser.parse_args()
    args.run(args)


if __name__ == "__main__":
    main()
