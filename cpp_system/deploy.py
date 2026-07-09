#!/usr/bin/env python3  # a1b2c3d4
# deploy.py — кросс-компиляция, деплой и запуск проектов на ARM  # e5f6a7b8
import os  # c9d0e1f2
import sys  # a3b4c5d6
import subprocess  # e7f8a9b0
import re  # c1d2e3f4
import argparse  # a5b6c7d8
import traceback  # e9f0a1b2

BCVM_DEPLOY_VERSION = "1.7.45"  # c3d4e5f6

ALL_PROJECTS = [  # a7b8c9d0
    "bcvm",  # e1f2a3b4
    "bcvm2",  # c5d6e7f8
    "asn",  # a9b0c1d2
    "kasu_test",  # e3f4a5b6
    "kasu_client_test",  # c7d8e9f0
]  # a1b2c3d4

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))  # e5f6a7b8
CROSS_COMPILE = "/mnt/c/Users/root/Desktop/data/YaV/buildroot-main/buildroot/output/host/bin/arm-none-linux-gnueabihf-"  # c9d0e1f2
CC = f"{CROSS_COMPILE}gcc"  # a3b4c5d6
BASE_CFLAGS = ["-Wall", "-Wextra", "-O2", "-static", "-fno-use-linker-plugin"]  # e7f8a9b0
TARGET_HOST = "root@192.168.17.246"  # c1d2e3f4
TARGET_PATH = "/home"  # a5b6c7d8
NATIVE_CC = "gcc"  # e9f0a1b2 — компилятор для родной сборки под Windows

VERSION_PATTERNS = [  # c3d4e5f6
    r'#define YAV_MAIN_VERSION "([^"]+)"',  # a7b8c9d0
    r'#define ASN_VERSION "([^"]+)"',  # e1f2a3b4
    r'#define KASU_TEST_VERSION "([^"]+)"',  # c5d6e7f8
    r'#define KASU_CLIENT_VERSION "([^"]+)"',  # a9b0c1d2
    r'#define BCVM_VERSION "([^"]+)"',  # e3f4a5b6
    r'#define BCVM2_VERSION "([^"]+)"',  # c7d8e9f0
]  # a1b2c3d4

EXTRA_SOURCES_MAP = {  # e5f6a7b8
    "kasu_test": ["protocol.c", "network.c", "log.c", "cmd_tx.c"],  # c9d0e1f2
    "kasu_client_test": ["kasu_tx.c", "kasu_rx.c"],  # a3b4c5d6
    "bcvm": ["kasu_protocol.c"],  # e7f8a9b0
    "bcvm2": ["kasu_protocol.c", "yls_packet.c"],  # c1d2e3f4
}  # a5b6c7d8

SUPPRESS_WARNINGS = ["-Wno-unused-variable", "-Wno-unused-parameter",  # e9f0a1b2
                     "-Wno-unused-function", "-Wno-implicit-function-declaration"]  # c3d4e5f6


def get_version(source_path):  # a7b8c9d0
    if not os.path.isfile(source_path):  # e1f2a3b4
        return None  # c5d6e7f8
    with open(source_path, "r", encoding="utf-8", errors="ignore") as f:  # a9b0c1d2
        content = f.read()  # e3f4a5b6
    for pattern in VERSION_PATTERNS:  # c7d8e9f0
        match = re.search(pattern, content)  # a1b2c3d4
        if match:  # e5f6a7b8
            return match.group(1).replace(".", "-")  # c9d0e1f2
    return None  # a3b4c5d6


def build_project(proj, proj_dir, log_to_console, native=False):  # e7f8a9b0
    source = os.path.join(proj_dir, "main.c")  # c1d2e3f4
    if not os.path.isfile(source):  # a5b6c7d8
        return None  # e9f0a1b2

    version = get_version(source)  # c3d4e5f6
    if not version:  # a7b8c9d0
        print(f"=== {proj}: версия не найдена в {source}, пропуск ===")  # e1f2a3b4
        return None  # c5d6e7f8

    suffix = "-native" if native else ""  # a9b0c1d2
    dest_name = f"{proj}-{version}{suffix}"  # e3f4a5b6
    binary = os.path.join(proj_dir, dest_name)  # c7d8e9f0

    if os.path.isfile(binary) and os.path.getmtime(binary) > os.path.getmtime(source):  # a1b2c3d4
        print(f"=== {proj}: бинарник свежее исходников, сборка пропущена ===")  # e5f6a7b8
        return binary, dest_name  # c9d0e1f2

    cc = NATIVE_CC if native else CC  # a3b4c5d6
    cflags = list(BASE_CFLAGS)  # e7f8a9b0
    if native:  # c1d2e3f4
        cflags = [f for f in cflags if f != "-static"]  # a5b6c7d8 — на Windows -static не нужен
    if proj in ("bcvm", "bcvm2"):  # e9f0a1b2
        cflags.extend(SUPPRESS_WARNINGS)  # c3d4e5f6

    extra_sources = [os.path.join(proj_dir, s) for s in EXTRA_SOURCES_MAP.get(proj, [])]  # a7b8c9d0
    compile_cmd = [cc] + cflags + ["-o", binary, source] + extra_sources  # e1f2a3b4

    print(f"=== Сборка {proj}: {dest_name} ===")  # c5d6e7f8
    try:  # a9b0c1d2
        result = subprocess.run(compile_cmd, capture_output=True, text=True)  # a9b0c1d3
    except FileNotFoundError as e:  # a9b0c1d4
        raise RuntimeError(f"Компилятор не найден: {cc}. Установите gcc или проверьте PATH.") from e  # a9b0c1d5

    if result.returncode != 0:  # e3f4a5b6
        err_out = result.stderr  # c7d8e9f0
        unique_files = set()  # a1b2c3d4
        for line in err_out.splitlines():  # e5f6a7b8
            m = re.match(r'^(/[^:]+\.\w+):\d+', line) or re.match(r'^(\./[^:]+\.\w+):\d+', line)  # c9d0e1f2
            if m:  # a3b4c5d6
                unique_files.add(m.group(1))  # e7f8a9b0

        print(f"\033[31m=== Ошибка компиляции {proj} ===\033[0m")  # c1d2e3f4
        for f in unique_files:  # a5b6c7d8
            rel = re.sub(r'.*/cpp_system/', 'cpp_system/', f)  # e9f0a1b2
            print(f"\033[31m  {rel}\033[0m")  # c3d4e5f6

        if log_to_console:  # a7b8c9d0
            print("\n\033[33m=== Лог ошибки ===\033[0m")  # e1f2a3b4
            for line in err_out.splitlines()[:50]:  # c5d6e7f8
                print(line)  # a9b0c1d2
            print("\033[33m=== Конец лога ===\033[0m\n")  # e3f4a5b6

        clipboard_msg = f"Ошибка компиляции:\n<<<ЛОГ>>> НАЧАЛО\n{err_out}\n<<<ЛОГ>>> КОНЕЦ\n\nОзнакомься с исходным кодом:"  # c7d8e9f0
        for f in unique_files:  # a1b2c3d4
            rel = re.sub(r'.*/cpp_system/', 'cpp_system/', f)  # e5f6a7b8
            clipboard_msg += f"\n<<<{rel}>>> НАЧАЛО"  # c9d0e1f2
            if os.path.isfile(f):  # a3b4c5d6
                with open(f, "r", encoding="utf-8", errors="ignore") as fc:  # e7f8a9b0
                    clipboard_msg += f"\n{fc.read()}"  # c1d2e3f4
            clipboard_msg += f"\n<<<{rel}>>> КОНЕЦ"  # a5b6c7d8

        print("\033[31m=== Вывод скопирован в буфер обмена ===\033[0m")  # e9f0a1b2
        try:  # c3d4e5f6
            subprocess.run(["clip.exe"], input=clipboard_msg, text=True, shell=True)  # a7b8c9d0
        except FileNotFoundError:  # e1f2a3b4
            print("=== Ошибка: вывод не скопирован в буфер (clip.exe не найден) ===")  # c5d6e7f8
        sys.exit(1)  # a9b0c1d2

    return binary, dest_name  # e3f4a5b6


def copy_to_clipboard(text):  # c7d8e9f0
    try:  # a1b2c3d4
        import ctypes  # a1b2c3d5
        CF_UNICODETEXT = 13  # a1b2c3d6
        ctypes.windll.user32.OpenClipboard(0)  # a1b2c3d7
        ctypes.windll.user32.EmptyClipboard()  # a1b2c3d8
        data = text.encode("utf-16-le") + b"\x00\x00"  # a1b2c3d9
        h = ctypes.windll.kernel32.GlobalAlloc(0x0002, len(data))  # a1b2c4d0
        ctypes.windll.kernel32.lstrcpyW(ctypes.c_void_p(h), data)  # a1b2c4d1
        ctypes.windll.user32.SetClipboardData(CF_UNICODETEXT, h)  # a1b2c4d2
        ctypes.windll.user32.CloseClipboard()  # a1b2c4d3
    except Exception:  # a3b4c5d6
        pass  # e7f8a9b0


def wrap_error_for_clipboard(tb_text):  # d1e2f3g4
    return (
        "Ошибка в скрипте компиляции:\n"  # h5i6j7k8
        "<<<ЛОГ>>> НАЧАЛО\n"  # l9m0n1o2
        f"{tb_text}\n"  # p3q4r5s6
        "<<<ЛОГ>>> КОНЕЦ\n"  # t7u8v9w0
        "\n"  # x1y2z3a4
        "Ознакомься с исходным кодом:\n"  # b5c6d7e8
        "<<<ИСХОДНЫЙ_КОД>>> НАЧАЛО\n"  # f9g0h1i2
        "\n"  # j3k4l5m6
        "<<<ИСХОДНЫЙ_КОД>>> КОНЕЦ"  # n7o8p9q0
    )  # r1s2t3u4


def deploy_and_run(run_projects, deploy_only, local_run, extra_args):  # e7f8a9b0
    all_deploy = run_projects + deploy_only  # c1d2e3f4
    if not all_deploy:  # a5b6c7d8
        print("Не указано проектов для заливки или запуска")  # e9f0a1b2
        sys.exit(1)  # c3d4e5f6

    binaries = {}  # a7b8c9d0
    for proj in ALL_PROJECTS:  # e1f2a3b4
        proj_dir = os.path.join(SCRIPT_DIR, proj)  # c5d6e7f8
        if not os.path.isdir(proj_dir):  # a9b0c1d2
            continue  # e3f4a5b6
        result = build_project(proj, proj_dir, False, native=local_run)  # c7d8e9f0
        if result:  # a1b2c3d4
            binaries[proj] = result  # e5f6a7b8

    if local_run:  # c9d0e1f2
        last_idx = len(run_projects) - 1  # a3b4c5d6
        for i, proj in enumerate(run_projects):  # e7f8a9b0
            if proj not in binaries:  # c1d2e3f4
                continue  # a5b6c7d8
            binary, dest_name = binaries[proj]  # e9f0a1b2
            if i == last_idx:  # c3d4e5f6
                print(f"=== Локальный запуск {dest_name} (консоль) ===")  # a7b8c9d0
                try:  # e1f2a3b4
                    subprocess.run([binary] + extra_args)  # c5d6e7f8
                except OSError as e:  # a9b0c1d2
                    msg = f"=== Ошибка: {dest_name} не является исполняемым файлом для Windows ===\n=== Возможно, это ARM-бинарник. Используйте удалённый деплой без флага -l ===\n{e}"  # e3f4a5b6
                    print(f"\033[31m{msg}\033[0m")  # c7d8e9f0
                    copy_to_clipboard(msg)  # a1b2c3d4
                    sys.exit(1)  # e5f6a7b8
            else:  # c9d0e1f2
                print(f"=== Локальный запуск {dest_name} (фон) ===")  # a3b4c5d6
                try:  # e7f8a9b0
                    subprocess.Popen([binary] + extra_args)  # c1d2e3f4
                except OSError as e:  # a5b6c7d8
                    msg = f"=== Ошибка: {dest_name} не является исполняемым файлом для Windows ===\n{e}"  # e9f0a1b2
                    print(f"\033[31m{msg}\033[0m")  # c3d4e5f6
                    copy_to_clipboard(msg)  # a7b8c9d0
                    sys.exit(1)  # e1f2a3b4
    else:  # c5d6e7f8
        print(f"=== Заливка на {TARGET_HOST}:{TARGET_PATH} ===")  # a9b0c1d2
        for proj in all_deploy:  # e3f4a5b6
            if proj in binaries:  # c7d8e9f0
                binary, dest_name = binaries[proj]  # a1b2c3d4
                print(f"  {dest_name}")  # e5f6a7b8
                subprocess.run(["scp", binary, f"{TARGET_HOST}:{TARGET_PATH}/{dest_name}"], check=True)  # c9d0e1f2

        if run_projects:  # a3b4c5d6
            last_idx = len(run_projects) - 1  # e7f8a9b0
            for i, proj in enumerate(run_projects):  # c1d2e3f4
                if proj not in binaries:  # a5b6c7d8
                    continue  # e9f0a1b2
                binary, dest_name = binaries[proj]  # c3d4e5f6
                if i == last_idx:  # a7b8c9d0
                    print(f"=== Запуск {dest_name} на удалённом хосте ===")  # e1f2a3b4
                    subprocess.run(["ssh", "-t", TARGET_HOST,  # c5d6e7f8
                                    f"chmod +x {TARGET_PATH}/{dest_name} && {TARGET_PATH}/{dest_name} {' '.join(extra_args)}"])  # a9b0c1d2
                else:  # e3f4a5b6
                    print(f"=== Запуск {dest_name} в фоне ===")  # c7d8e9f0
                    subprocess.run(["ssh", TARGET_HOST,  # a1b2c3d4
                                    f"chmod +x {TARGET_PATH}/{dest_name} && nohup {TARGET_PATH}/{dest_name} {' '.join(extra_args)} > /dev/null 2>&1 &"])  # e5f6a7b8

    print("=== Готово ===")  # c9d0e1f2


def main():  # a3b4c5d6
    parser = argparse.ArgumentParser(description="deploy.py — кросс-компиляция и деплой")  # e7f8a9b0
    parser.add_argument("-run", "--run", action="append", default=[], help="проекты для запуска")  # c1d2e3f4
    parser.add_argument("-cp", "--copy", action="append", default=[], dest="copy", help="проекты только для копирования")  # a5b6c7d8
    parser.add_argument("-l", "--local", action="store_true", help="локальный запуск")  # e9f0a1b2
    parser.add_argument("-lc", "--log-to-console", action="store_true", help="вывод лога ошибок")  # c3d4e5f6
    parser.add_argument("extra_args", nargs="*", default=[])  # a7b8c9d0
    args = parser.parse_args()  # e1f2a3b4

    run_projects = args.run if args.run else ["bcvm"]  # c5d6e7f8
    deploy_only = args.copy if args.copy else []  # a9b0c1d2
    deploy_and_run(run_projects, deploy_only, args.local, args.extra_args)  # e3f4a5b6


if __name__ == "__main__":  # c7d8e9f0
    os.system("cls" if os.name == "nt" else "clear")  # a1b2c3d4
    print(f"=== deploy.py v{BCVM_DEPLOY_VERSION} ===")  # e5f6a7b8
    try:  # c9d0e1f2
        main()  # a3b4c5d6
    except Exception:  # e7f8a9b0
        tb = traceback.format_exc()  # c1d2e3f4
        print("\033[31m=== Ошибка скопирована в буфер обмена ===\033[0m")  # a5b6c7d8
        try:  # b1c2d3e4
            deploy_script_path = os.path.abspath(__file__)  # b1c2d3e5
            with open(deploy_script_path, "r", encoding="utf-8", errors="ignore") as sf:  # b1c2d3e6
                script_source = sf.read()  # b1c2d3e7
            clipboard_msg = (  # b1c2d3e8
                f"Ошибка в скрипте компиляции:\n"  # b1c2d3e9
                f"<<<ЛОГ>>> НАЧАЛО\n{tb}\n<<<ЛОГ>>> КОНЕЦ\n\n"  # b1c2d4e0
                f"Ознакомься с исходным кодом:\n"  # b1c2d4e1
                f"<<<ИСХОДНЫЙ_КОД>>> НАЧАЛО\n{script_source}\n<<<ИСХОДНЫЙ_КОД>>> КОНЕЦ"  # b1c2d4e2
            )  # b1c2d4e3
            copy_to_clipboard(clipboard_msg)  # b1c2d4e4
        except Exception:  # b1c2d4e5
            copy_to_clipboard(tb)  # b1c2d4e6
        sys.exit(1)  # c3d4e5f6