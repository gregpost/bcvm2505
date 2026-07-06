# prompt_helper.py - Помощник для создания промптов и обновления проектов по ответам ИИ

import argparse
import os
import re
import sys
import threading
import tkinter as tk
import tkinter.messagebox as mb
import pyperclip
from datetime import datetime
from pynput import keyboard

PROMPT_HELPER_VERSION = '1.0.36'
HOTKEY_REPLACE = '<ctrl>+<alt>+<shift>'
HOTKEY_PASTE = '<ctrl>+<alt>+{digit}'
HOTKEY_PASTE_V = '<ctrl>+<shift>+{digit}'
DEFAULT_DIRS = [
    r'C:\Users\root\Desktop\shared\repo\bcvm2505\cpp_system',
    r'C:\Users\root\Desktop\shared\repo\bcvm2505\py', 
]
ALLOWED_EXTS = {'.c', '.cpp', '.h', '.sh', '.bat', '.ps1', '.json', '.py'}


def parse_replacements(content):
    """Извлекает список замен (old, ``new) и коммит из текста."""
    pattern = r'<<<ЗАМЕНА_\d+>>> НАЧАЛО\s*Заменить:\s*```\s*(.*?)```\s*На:\s*```\s*(.*?)```\s*<<<ЗАМЕНА_\d+>>> КОНЕЦ'
    replacements = re.findall(pattern, content, re.DOTALL)
    commit_match = re.search(r'(?:fix|feat|chore|refactor|secur|build)\(.+?\):\s*.+', content)
    commit_msg = commit_match.group(0).strip() if commit_match else ''
    if not commit_msg:
        print("\n\033[93mПредупреждение: сообщение коммита не найдено\033[0m\n")
    return replacements, commit_msg


def find_file_with_block(root_dirs, block):
    """Ищет файл с блоком с нормализацией переводов строк."""
    matches = []
    searched = []
    block_normalized = block.replace('\r\n', '\n').encode('utf-8')
    for root_dir in root_dirs:
        if not os.path.exists(root_dir):
            continue
        for dirpath, _, filenames in os.walk(root_dir):
            for filename in filenames:
                if os.path.splitext(filename)[1].lower() not in ALLOWED_EXTS:
                    continue
                filepath = os.path.join(dirpath, filename)
                searched.append(filepath)
                try:
                    with open(filepath, 'rb') as f:
                        content = f.read().replace(b'\r\n', b'\n')
                        if block_normalized in content:
                            matches.append(filepath)
                except Exception:
                    continue
    return matches, searched


def apply_replacement(filepath, old, new):
    """Заменяет old на new с нормализацией переводов строк."""
    try:
        with open(filepath, 'rb') as f:
            content = f.read()
        old_normalized = old.replace('\r\n', '\n').encode('utf-8')
        new_normalized = new.replace('\r\n', '\n').encode('utf-8')
        content_normalized = content.replace(b'\r\n', b'\n')
        if old_normalized not in content_normalized:
            return False
        content_normalized = content_normalized.replace(old_normalized, new_normalized, 1)
        with open(filepath, 'wb') as f:
            f.write(content_normalized)
        print(f"\n\033[92mЗамена выполнена: {filepath}\033[0m\n")
        return True
    except Exception as e:
        print(f"Ошибка: {e}")
        return False


def process_replacements(root_dirs, content):
    """Обрабатывает все замены из текста. Возвращает (успех, сообщение, commit_msg)."""
    replacements, commit_msg = parse_replacements(content)
    if not replacements:
        return False, "Не найдено блоков для замены", ""

    _, all_searched = find_file_with_block(root_dirs, "")
    for i, (old, new) in enumerate(replacements, 1):
        old = old.rstrip()
        new = new.rstrip()

        matches, searched = find_file_with_block(root_dirs, old)

        if len(matches) == 0:
            searched_list = "\n".join(sorted(set(all_searched)))
            print(f"\n\033[91mЗамена {i}: блок не найден\033[0m")
            print(f"Искомый блок (repr): {repr(old[:200])}")
            for f in searched:
                try:
                    with open(f, 'rb') as ff:
                        fc = ff.read().replace(b'\r\n', b'\n').decode('utf-8')
                        if old.replace('\r\n', '\n')[:50] in fc:
                            print(f"  Найден в (частично): {f}")
                except:
                    pass
            print(f"Проверено файлов: {len(set(all_searched))}")
            return False, f"Замена {i}: блок не найден\nПроверено файлов: {len(set(all_searched))}\n{searched_list}", ""

        if len(matches) > 1:
            return False, f"Замена {i}: блок найден в нескольких файлах:\n" + "\n".join(matches), ""

        if not apply_replacement(matches[0], old, new):
            return False, f"Замена {i}: не удалось выполнить замену в {matches[0]}", ""

    return True, f"Выполнено замен: {len(replacements)}", commit_msg


def paste_files(list_file):
    """Читает список файлов из list_file и возвращает склеенное содержимое."""
    if not os.path.exists(list_file):
        return None, f"Файл {list_file} не найден"

    with open(list_file, 'r', encoding='utf-8') as f:
        paths = [line.strip() for line in f if line.strip()]

    if not paths:
        return None, "Список файлов пуст"

    result = []
    for filepath in paths:
        if not os.path.exists(filepath):
            return None, f"Файл {filepath} не найден"
        try:
            with open(filepath, 'r', encoding='utf-8') as f:
                content = f.read()
                filename = os.path.basename(filepath)
                result.append(f"<<<{filename}> START\n{content.rstrip()}\n<<<{filename}> END")
        except Exception as e:
            return None, f"Ошибка чтения {filepath}: {e}"

    return "\n".join(result), None


class App:
    def __init__(self, root, project_dirs):
        self.root = root
        self.project_dirs = project_dirs
        root.title("Prompt Helper")
        root.geometry("400x200")
        root.resizable(False, False)
        root.attributes('-topmost', True)

        self.label = tk.Label(root, text=f"Prompt Helper v{PROMPT_HELPER_VERSION}",
                              justify=tk.LEFT)
        self.label.pack(pady=5)

        self.btn_frame = tk.Frame(root)
        self.btn_frame.pack(pady=5)
        self.btn_replace = tk.Button(self.btn_frame, text="Замена (Ctrl+Alt+Shift)", command=self.on_replace)
        self.btn_replace.pack(side=tk.LEFT, padx=2)
        self.paste_buttons = []
        for digit in range(1, 10):
            btn = tk.Button(self.btn_frame, text=f"f{digit}", command=lambda d=digit: self.on_paste(d))
            btn.pack(side=tk.LEFT, padx=1)
            self.paste_buttons.append(btn)

        self.btn_paste_v_frame = tk.Frame(root)
        self.btn_paste_v_frame.pack(pady=5)
        self.paste_v_buttons = []
        for digit in range(1, 10):
            btn = tk.Button(self.btn_paste_v_frame, text=f"V-f{digit}", command=lambda d=digit: self.on_paste_v(d))
            btn.pack(side=tk.LEFT, padx=1)
            self.paste_v_buttons.append(btn)

        self.status = tk.Label(root, text="Ожидание...", fg="gray")
        self.status.pack(pady=5)

        self.listener = None
        self.start_hotkeys()

        root.protocol("WM_DELETE_WINDOW", self.on_close)

    def _make_paste_handler(self, digit):
        return lambda: self.root.after(0, self.on_paste, digit)

    def _make_paste_v_handler(self, digit):
        return lambda: self.root.after(0, self.on_paste_v, digit)

    def start_hotkeys(self):
        hotkeys = {}
        hotkeys[HOTKEY_REPLACE] = lambda: self.root.after(0, self.on_replace)
        for digit in range(1, 10):
            hotkeys[HOTKEY_PASTE.format(digit=digit)] = self._make_paste_handler(digit)
            hotkeys[HOTKEY_PASTE_V.format(digit=digit)] = self._make_paste_v_handler(digit)
        self.listener = keyboard.GlobalHotKeys(hotkeys)
        self.listener.start()

    def on_replace(self):
        self.status.config(text=f"[{datetime.now().strftime('%H:%M:%S')}] Ctrl+Alt+Shift: чтение буфера...", fg="blue")
        content = pyperclip.paste()
        if not content.strip():
            self.status.config(text=f"[{datetime.now().strftime('%H:%M:%S')}] Ошибка: буфер обмена пуст", fg="red")
            self.flash_window()
            return
        success, msg, commit_msg = process_replacements(self.project_dirs, content)
        if success:
            if commit_msg:
                pyperclip.copy(commit_msg)
                print(f"\n\033[92mКоммит в буфер: {commit_msg}\033[0m\n")
            self.status.config(text=f"[{datetime.now().strftime('%H:%M:%S')}] {msg}", fg="green")
        else:
            self.status.config(text=f"[{datetime.now().strftime('%H:%M:%S')}] {msg}", fg="red")
            self.flash_window()

    def on_paste(self, digit):
        list_file = f"f{digit}"
        content, error = paste_files(list_file)
        if error:
            self.status.config(text=f"[{datetime.now().strftime('%H:%M:%S')}] {error}", fg="red")
            self.flash_window()
            return
        pyperclip.copy(content)
        self.root.clipboard_clear()
        self.root.clipboard_append(content)
        self.root.update()
        with open(list_file, 'r', encoding='utf-8') as f:
            files = [line.strip() for line in f if line.strip()]
        print(f"\n\033[92mCtrl+Alt+{digit}: в буфер из {list_file}\033[0m")
        for fn in files:
            print(f"  {fn}")
        print()
        self.root.after(100, self._paste_ctrl_v)
        self.status.config(text=f"[{datetime.now().strftime('%H:%M:%S')}] Вставлено из {list_file} ({len(files)} файлов)", fg="green")

    def _paste_ctrl_v(self):
        import ctypes
        from ctypes import wintypes
        user32 = ctypes.windll.user32
        VK_CONTROL = 0x11
        VK_V = 0x56
        KEYEVENTF_KEYUP = 0x0002
        user32.keybd_event(VK_CONTROL, 0, 0, 0)
        user32.keybd_event(VK_V, 0, 0, 0)
        user32.keybd_event(VK_V, 0, KEYEVENTF_KEYUP, 0)
        user32.keybd_event(VK_CONTROL, 0, KEYEVENTF_KEYUP, 0)

    def on_paste_v(self, digit):
        self.on_paste(digit)

    def flash_window(self):
        try:
            self.root.attributes('-topmost', True)
            self.root.after(200, lambda: self.root.attributes('-topmost', False))
        except Exception:
            pass

    def on_close(self):
        if self.listener:
            self.listener.stop()
        self.root.destroy()


def main():
    parser = argparse.ArgumentParser(description='Помощник для создания промптов и обновления проектов по ответам ИИ')
    parser.add_argument('input_file', nargs='?', help='Файл с описанием замен')
    parser.add_argument('--dir', action='append', help='Корневая папка проекта (можно указать несколько)')
    args = parser.parse_args()

    project_dirs = args.dir if args.dir else DEFAULT_DIRS
    for d in project_dirs:
        if not os.path.exists(d):
            mb.showerror("Ошибка", f"Папка {d} не найдена")
            sys.exit(1)

    if args.input_file:
        if not os.path.exists(args.input_file):
            mb.showerror("Ошибка", f"Файл {args.input_file} не найден")
            sys.exit(1)

        with open(args.input_file, 'r', encoding='utf-8') as f:
            content = f.read()

        success, msg, commit_msg = process_replacements(project_dirs, content)
        if success:
            if commit_msg:
                pyperclip.copy(commit_msg)
                print(f"\n\033[92mКоммит в буфер: {commit_msg}\033[0m\n")
            mb.showinfo("Готово", msg)
        else:
            mb.showerror("Ошибка", msg)
            sys.exit(1)

    print(f"\nPrompt Helper v{PROMPT_HELPER_VERSION}\n")
    root = tk.Tk()
    app = App(root, project_dirs)
    root.mainloop()


if __name__ == '__main__':
    main()

