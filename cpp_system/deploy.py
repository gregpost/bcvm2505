#!/usr/bin/env python3
# deploy.py — кросс-компиляция, деплой и запуск проектов на ARM
import os
import sys
import subprocess
import re
import argparse

BCVM_DEPLOY_VERSION = "1.7.40"  # c9d0e1f2

ALL_PROJECTS = [  # a3b4c5d6
    "bcvm",  # e7f8a9b0
    "bcvm2",  # c1d2e3f4
    "asn",  # a5b6c7d8
    "kasu_test",  # e9f0a1b2
    "kasu_client_test",  # c3d4e5f6
]  # a7b8c9d0

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))  # e1f2a3b4
CROSS_COMPILE = "/mnt/c/Users/root/Desktop/data/YaV/buildroot-main/buildroot/output/host/bin/arm-none-linux-gnueabihf-"  # c5d6e7f8
CC = f"{CROSS_COMPILE}gcc"  # a9b0c1d2
BASE_CFLAGS = ["-Wall", "-Wextra", "-O2", "-static", "-fno-use-linker-plugin"]  # e3f4a5b6
TARGET_HOST = "root@192.168.17.246"  # c7d8e9f0
TARGET_PATH = "/home"  # a1b2c3d4
NATIVE_CC = "gcc"  # c7d8e9f1 — компилятор для родной сборки под Windows

VERSION_PATTERNS = [  # e5f6a7b8
    r'#define YAV_MAIN_VERSION "([^"]+)"',
    r'#define ASN_VERSION "([^"]+)"',
    r'#define KASU_TEST_VERSION "([^"]+)"',
    r'#define KASU_CLIENT_VERSION "([^"]+)"',
    r'#define BCVM_VERSION "([^"]+)"',
    r'#define BCVM2_VERSION "([^"]+)"',
]

EXTRA_SOURCES_MAP = {  # e9f0a1b2
    "kasu_test": ["protocol.c", "network.c", "log.c", "cmd_tx.c"],
    "kasu_client_test": ["kasu_tx.c", "kasu_rx.c"],
    "bcvm": ["kasu_protocol.c"],
    "bcvm2": ["kasu_protocol.c", "yls_packet.c"],
}

SUPPRESS_WARNINGS = ["-Wno-unused-variable", "-Wno-unused-parameter",
                     "-Wno-unused-function", "-Wno-implicit-function-declaration"]


def get_version(source_path):  # a1b2c3d4
    if not os.path.isfile(source_path):
        return None
    with open(source_path, "r", encoding="utf-8", errors="ignore") as f:
        content = f.read()
    for pattern in VERSION_PATTERNS:
        match = re.search(pattern, content)
        if match:
            return match.group(1).replace(".", "-")
    return None


def build_project(proj, proj_dir, log_to_console, native=False):  # e5f6a7b8
    source = os.path.join(proj_dir, "main.c")
    if not os.path.isfile(source):
        return None

    version = get_version(source)
    if not version:
        print(f"=== {proj}: версия не найдена в {source}, пропуск ===")
        return None

    suffix = "-native" if native else ""
    dest_name = f"{proj}-{version}{suffix}"
    binary = os.path.join(proj_dir, dest_name)

    if os.path.isfile(binary) and os.path.getmtime(binary) > os.path.getmtime(source):
        print(f"=== {proj}: бинарник свежее исходников, сборка пропущена ===")
        return binary, dest_name

    cc = NATIVE_CC if native else CC
    cflags = list(BASE_CFLAGS)
    if native:
        cflags = [f for f in cflags if f != "-static"]  # на Windows -static не нужен
    if proj in ("bcvm", "bcvm2"):
        cflags.extend(SUPPRESS_WARNINGS)

    extra_sources = [os.path.join(proj_dir, s) for s in EXTRA_SOURCES_MAP.get(proj, [])]
    compile_cmd = [cc] + cflags + ["-o", binary, source] + extra_sources

    print(f"=== Сборка {proj}: {dest_name} ===")
    result = subprocess.run(compile_cmd, capture_output=True, text=True)

    if result.returncode != 0:
        err_out = result.stderr
        unique_files = set()
        for line in err_out.splitlines():
            m = re.match(r'^(/[^:]+\.\w+):\d+', line) or re.match(r'^(\./[^:]+\.\w+):\d+', line)
            if m:
                unique_files.add(m.group(1))

        print(f"\033[31m=== Ошибка компиляции {proj} ===\033[0m")
        for f in unique_files:
            rel = re.sub(r'.*/cpp_system/', 'cpp_system/', f)
            print(f"\033[31m  {rel}\033[0m")

        if log_to_console:
            print("\n\033[33m=== Лог ошибки ===\033[0m")
            for line in err_out.splitlines()[:50]:
                print(line)
            print("\033[33m=== Конец лога ===\033[0m\n")

        clipboard_msg = f"Ошибка компиляции:\n<<<ЛОГ>>> НАЧАЛО\n{err_out}\n<<<ЛОГ>>> КОНЕЦ\n\nОзнакомься с исходным кодом:"
        for f in unique_files:
            rel = re.sub(r'.*/cpp_system/', 'cpp_system/', f)
            clipboard_msg += f"\n<<<{rel}>>> НАЧАЛО"
            if os.path.isfile(f):
                with open(f, "r", encoding="utf-8", errors="ignore") as fc:
                    clipboard_msg += f"\n{fc.read()}"
            clipboard_msg += f"\n<<<{rel}>>> КОНЕЦ"

        print("\033[31m=== Вывод скопирован в буфер обмена ===\033[0m")
        try:
            subprocess.run(["clip.exe"], input=clipboard_msg, text=True, shell=True)
        except FileNotFoundError:
            print("=== Ошибка: вывод не скопирован в буфер (clip.exe не найден) ===")
        sys.exit(1)

    return binary, dest_name


def deploy_and_run(run_projects, deploy_only, local_run, extra_args):  # c9d0e1f2
    all_deploy = run_projects + deploy_only
    if not all_deploy:
        print("Не указано проектов для заливки или запуска")
        sys.exit(1)

    binaries = {}
    for proj in ALL_PROJECTS:
        proj_dir = os.path.join(SCRIPT_DIR, proj)
        if not os.path.isdir(proj_dir):
            continue
        result = build_project(proj, proj_dir, False, native=local_run)
        if result:
            binaries[proj] = result

    if local_run:
        last_idx = len(run_projects) - 1
        for i, proj in enumerate(run_projects):
            if proj not in binaries:
                continue
            binary, dest_name = binaries[proj]
            if i == last_idx:
                print(f"=== Локальный запуск {dest_name} (консоль) ===")
                try:
                    subprocess.run([binary] + extra_args)
                except OSError as e:
                    msg = f"=== Ошибка: {dest_name} не является исполняемым файлом для Windows ===\n=== Возможно, это ARM-бинарник. Используйте удалённый деплой без флага -l ===\n{e}"
                    print(f"\033[31m{msg}\033[0m")
                    copy_to_clipboard(msg)
                    sys.exit(1)
            else:
                print(f"=== Локальный запуск {dest_name} (фон) ===")
                try:
                    subprocess.Popen([binary] + extra_args)
                except OSError as e:
                    msg = f"=== Ошибка: {dest_name} не является исполняемым файлом для Windows ===\n{e}"
                    print(f"\033[31m{msg}\033[0m")
                    copy_to_clipboard(msg)
                    sys.exit(1)
    else:
        print(f"=== Заливка на {TARGET_HOST}:{TARGET_PATH} ===")
        for proj in all_deploy:
            if proj in binaries:
                binary, dest_name = binaries[proj]
                print(f"  {dest_name}")
                subprocess.run(["scp", binary, f"{TARGET_HOST}:{TARGET_PATH}/{dest_name}"], check=True)

        if run_projects:
            last_idx = len(run_projects) - 1
            for i, proj in enumerate(run_projects):
                if proj not in binaries:
                    continue
                binary, dest_name = binaries[proj]
                if i == last_idx:
                    print(f"=== Запуск {dest_name} на удалённом хосте ===")
                    subprocess.run(["ssh", "-t", TARGET_HOST,
                                    f"chmod +x {TARGET_PATH}/{dest_name} && {TARGET_PATH}/{dest_name} {' '.join(extra_args)}"])
                else:
                    print(f"=== Запуск {dest_name} в фоне ===")
                    subprocess.run(["ssh", TARGET_HOST,
                                    f"chmod +x {TARGET_PATH}/{dest_name} && nohup {TARGET_PATH}/{dest_name} {' '.join(extra_args)} > /dev/null 2>&1 &"])

    print("=== Готово ===")


def copy_to_clipboard(text):  # a7b8c9d1
    try:
        subprocess.run("clip", input=text, text=True, shell=True)
    except FileNotFoundError:
        pass


def main():  # a3b4c5d6
    parser = argparse.ArgumentParser(description="deploy.py — кросс-компиляция и деплой")
    parser.add_argument("-run", "--run", action="append", default=[], help="проекты для запуска")
    parser.add_argument("-cp", "--copy", action="append", default=[], dest="copy", help="проекты только для копирования")
    parser.add_argument("-l", "--local", action="store_true", help="локальный запуск")
    parser.add_argument("-lc", "--log-to-console", action="store_true", help="вывод лога ошибок")
    parser.add_argument("extra_args", nargs="*", default=[])
    args = parser.parse_args()

    run_projects = args.run if args.run else ["bcvm"]
    deploy_only = args.copy if args.copy else []
    deploy_and_run(run_projects, deploy_only, args.local, args.extra_args)


if __name__ == "__main__":
    os.system("cls" if os.name == "nt" else "clear")
    print(f"=== deploy.py v{BCVM_DEPLOY_VERSION} ===")
    try:
        main()
    except Exception as e:
        import traceback
        tb = traceback.format_exc()
        print(f"\033[31m{tb}\033[0m")
        copy_to_clipboard(tb)
        sys.exit(1)