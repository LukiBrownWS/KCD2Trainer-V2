#!/usr/bin/env python3
"""Persistent task queue of the Ralph runner: the owner's CLI and the runner's next/finish/recover.

State lives in <main repository>/.ralph (RALPH_HOME overrides it), shared by every worktree.
"""
import argparse
import json
import os
import subprocess
import sys
import time
from contextlib import contextmanager
from datetime import datetime
from pathlib import Path

PRIORITIES = ("high", "normal", "low")
NOTHING_TO_DO = 3
HEARTBEAT_STALE_S = 30
STATUS_PL = {"pending": "oczekuje", "running": "w toku", "done": "wykonane", "failed": "błąd",
             "cancelled": "anulowane"}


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


@contextmanager
def queue():
    """Read-modify-write under a lock file, saved atomically."""
    directory = home()
    directory.mkdir(parents=True, exist_ok=True)
    lock = directory / "queue.lock"
    deadline = time.time() + 30
    while True:
        try:
            handle = os.open(lock, os.O_CREAT | os.O_EXCL | os.O_WRONLY)
            break
        except (FileExistsError, PermissionError):
            try:
                if time.time() - lock.stat().st_mtime > 60:  # left by a killed process
                    lock.unlink()
                    continue
            except OSError:
                pass
            if time.time() > deadline:
                raise SystemExit(f"ralph: kolejka zablokowana ({lock})")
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
        os.close(handle)
        lock.unlink(missing_ok=True)


def find(data, task_id):
    for task in data["tasks"]:
        if task["id"] == task_id:
            return task
    raise SystemExit(f"ralph: nie ma zadania {task_id}")


def git(*args):
    try:
        done = subprocess.run(["git", *args], capture_output=True, encoding="utf-8", errors="replace")
    except OSError:
        return ""
    return done.stdout.strip() if done.returncode == 0 else ""


def cmd_task(args):
    text = " ".join(args.text).strip()
    if not text:
        raise SystemExit("ralph: puste zadanie")
    with queue() as data:
        task = {"id": data["next_id"], "text": text, "priority": args.priority, "added": now(),
                "status": "pending", "result": "", "error": "", "report": "", "commits": [], "files": [],
                "base": "", "started": "", "finished": "", "attempts": 0}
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
        if task["commits"]:
            print(f"     commity: {' '.join(task['commits'])}")
        if task["report"]:
            print(f"     raport: {task['report']}")


def runner_alive():
    try:
        return time.time() - (home() / "heartbeat").stat().st_mtime < HEARTBEAT_STALE_S
    except OSError:
        return False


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


def cmd_next(args):
    """Claims the next task, writes its prompt and prints its id."""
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
                    attempts=task["attempts"] + 1)
    print(task["id"])


def cmd_finish(args):
    report = report_path(args.id)
    body = report.read_text(encoding="utf-8", errors="replace") if report.exists() else ""
    with queue() as data:
        task = find(data, args.id)
        if task["status"] != "running":
            return
        if args.exit != 0:
            error = f"claude zakończył się kodem {args.exit}"
        elif not body:
            error = "brak raportu z realizacji"
        elif body.lstrip("﻿").splitlines()[0].strip() != "STATUS: done":
            error = "raport nie potwierdza wykonania (szczegóły w raporcie)"
        else:
            error = ""
        if task["base"]:
            task["commits"] = git("log", "--format=%h", f"{task['base']}..HEAD").split()
            task["files"] = git("diff", "--name-only", task["base"], "HEAD").splitlines()
        task.update(status="failed" if error else "done", error=error, finished=now(),
                    result=body[:4000], report=report.as_posix() if body else "")
    print(f"Zadanie {args.id}: {'błąd - ' + error if error else 'wykonane'}")


def cmd_recover(args):
    """Called by a starting runner: whatever is still 'running' was interrupted.

    Refused while another runner is alive; claiming the heartbeat under the lock makes this one it.
    """
    with queue() as data:
        if runner_alive():
            raise SystemExit("ralph: inny runner już działa na tej kolejce (po awarii odczekaj 30 s)")
        (home() / "heartbeat").touch()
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
    for name, run in (("cancel", cmd_cancel), ("finish", cmd_finish)):
        command = commands.add_parser(name)
        command.add_argument("id", type=int)
        command.set_defaults(run=run)
        if name == "finish":
            command.add_argument("--exit", type=int, default=0)
    commands.add_parser("next").set_defaults(run=cmd_next)
    commands.add_parser("recover").set_defaults(run=cmd_recover)
    args = parser.parse_args()
    args.run(args)


if __name__ == "__main__":
    main()
