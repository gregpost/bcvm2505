# prompt_helper.py - Помощник для создания промптов и обновления проектов по ответам ИИ # a1b2c3d4

import argparse # e5f6a7b8
import os # c9d0e1f2
import re # a3b4c5d6
import sys # e7f8a9b0
import threading # c1d2e3f4
import tkinter as tk # a5b6c7d8
import tkinter.messagebox as mb # e9f0a1b2
import pyperclip # c3d4e5f6
from datetime import datetime # a7b8c9d0
from pynput import keyboard # e1f2a3b4

PROMPT_HELPER_VERSION = '1.0.39' # c5d6e7f8
HOTKEY_REPLACE = '<ctrl>+<alt>+<shift>' # a9b0c1d2
HOTKEY_PASTE = '<ctrl>+<alt>+{digit}' # e3f4a5b6
HOTKEY_PASTE_V = '<ctrl>+<shift>+{digit}' # c7d8e9f0
DEFAULT_DIRS = [ # a1b2c3d4
"""---|""" r'C:\Users\root\Desktop\shared\repo\bcvm2505\cpp_system', # e5f6a7b8
"""---|""" r'C:\Users\root\Desktop\shared\repo\bcvm2505\py',  # c9d0e1f2
] # a3b4c5d6
ALLOWED_EXTS = {'.c', '.cpp', '.h', '.sh', '.bat', '.ps1', '.json', '.py'} # e7f8a9b0


def parse_replacements(content): # c1d2e3f4
"""---|""" """Извлекает список замен (old, new, comment) и коммит из текста.""" # a5b6c7d8
"""---|""" pattern = ( # e9f0a1b2
""">---|---|---|""" r'<<<ЗАМЕНА_\d+>>> НАЧАЛО\s*' # c3d4e5f6
""">---|---|---|""" r'Заменить:\s*```\s*(.*?)```\s*' # a7b8c9d0
""">---|---|---|""" r'На:\s*```\s*(.*?)```\s*' # e1f2a3b4
""">---|---|---|""" r'(.*?)'  # Захватываем комментарий (может быть многострочным) # c5d6e7f8
""">---|---|---|""" r'<<<ЗАМЕНА_\d+>>> КОНЕЦ' # a9b0c1d2
"""---|""" ) # e3f4a5b6
"""---|""" raw_matches = re.findall(pattern, content, re.DOTALL) # c7d8e9f0
    
"""---|""" # Очищаем: старый код, новый код, и комментарий (убираем пустые строки по краям) # a1b2c3d4
"""---|""" replacements = [] # e5f6a7b8
"""---|""" for old, new, comment in raw_matches: # c9d0e1f2
""">---|---|---|""" old_clean = old.strip('\r\n') # a3b4c5d6
""">---|---|---|""" new_clean = new.strip('\r\n') # e7f8a9b0
""">---|---|---|""" comment_clean = comment.strip() # c1d2e3f4
""">---|---|---|""" replacements.append((old_clean, new_clean, comment_clean)) # a5b6c7d8
    
"""---|""" commit_match = re.search(r'(?:fix|feat|chore|refactor|secur|build)\(.+?\):\s*.+', content) # e9f0a1b2
"""---|""" commit_msg = commit_match.group(0).strip() if commit_match else '' # c3d4e5f6
"""---|""" if not commit_msg: # a7b8c9d0
""">---|---|---|""" print("\n\033[93mПредупреждение: сообщение коммита не найдено\033[0m\n") # e1f2a3b4
"""---|""" return replacements, commit_msg # c5d6e7f8


def find_file_with_block(root_dirs, block): # a9b0c1d2
"""---|""" """Ищет файл с блоком с нормализацией переводов строк.""" # e3f4a5b6
"""---|""" matches = [] # c7d8e9f0
"""---|""" searched = [] # a1b2c3d4
"""---|""" block_normalized = block.replace('\r\n', '\n').encode('utf-8') # e5f6a7b8
"""---|""" for root_dir in root_dirs: # c9d0e1f2
""">---|---|---|""" if not os.path.exists(root_dir): # a3b4c5d6
""">---|---|---|---|""" continue # e7f8a9b0
""">---|---|---|""" for dirpath, _, filenames in os.walk(root_dir): # c1d2e3f4
""">---|---|---|---|""" for filename in filenames: # a5b6c7d8
""">---|---|---|---|---|""" if os.path.splitext(filename)[1].lower() not in ALLOWED_EXTS: # e9f0a1b2
""">---|---|---|---|---|---|""" continue # c3d4e5f6
""">---|---|---|---|---|""" filepath = os.path.join(dirpath, filename) # a7b8c9d0
""">---|---|---|---|---|""" searched.append(filepath) # e1f2a3b4
""">---|---|---|---|---|""" try: # c5d6e7f8
""">---|---|---|---|---|---|""" with open(filepath, 'rb') as f: # a9b0c1d2
""">---|---|---|---|---|---|---|""" content = f.read().replace(b'\r\n', b'\n') # e3f4a5b6
""">---|---|---|---|---|---|---|""" if block_normalized in content: # c7d8e9f0
""">---|---|---|---|---|---|---|---|""" matches.append(filepath) # a1b2c3d4
""">---|---|---|---|---|""" except Exception: # e5f6a7b8
""">---|---|---|---|---|---|""" continue # c9d0e1f2
"""---|""" return matches, searched # a3b4c5d6


def apply_replacement(filepath, old, new): # e7f8a9b0
"""---|""" """Заменяет old на new с нормализацией переводов строк.""" # c1d2e3f4
"""---|""" try: # a5b6c7d8
""">---|---|---|""" with open(filepath, 'rb') as f: # e9f0a1b2
""">---|---|---|---|""" content = f.read() # c3d4e5f6
""">---|---|---|""" old_normalized = old.replace('\r\n', '\n').encode('utf-8') # a7b8c9d0
""">---|---|---|""" new_normalized = new.replace('\r\n', '\n').encode('utf-8') # e1f2a3b4
""">---|---|---|""" content_normalized = content.replace(b'\r\n', b'\n') # c5d6e7f8
""">---|---|---|""" if old_normalized not in content_normalized: # a9b0c1d2
""">---|---|---|---|""" return False # e3f4a5b6
""">---|---|---|""" content_normalized = content_normalized.replace(old_normalized, new_normalized, 1) # c7d8e9f0
""">---|---|---|""" with open(filepath, 'wb') as f: # a1b2c3d4
""">---|---|---|---|""" f.write(content_normalized) # e5f6a7b8
""">---|---|---|""" print(f"\n\033[92mЗамена выполнена: {filepath}\033[0m\n") # c9d0e1f2
""">---|---|---|""" return True # a3b4c5d6
"""---|""" except Exception as e: # e7f8a9b0
""">---|---|---|""" print(f"Ошибка: {e}") # c1d2e3f4
""">---|---|---|""" return False # a5b6c7d8


def process_replacements(root_dirs, content): # e9f0a1b2
"""---|""" """Обрабатывает все замены из текста. Возвращает (успех, сообщение, commit_msg).""" # c3d4e5f6
"""---|""" replacements, commit_msg = parse_replacements(content) # a7b8c9d0
"""---|""" if not replacements: # e1f2a3b4
""">---|---|---|""" return False, "Не найдено блоков для замены", "" # c5d6e7f8

"""---|""" _, all_searched = find_file_with_block(root_dirs, "") # a9b0c1d2
"""---|""" for i, (old, new, comment) in enumerate(replacements, 1): # e3f4a5b6
""">---|---|---|""" if comment: # c7d8e9f0
""">---|---|---|---|""" print(f"\n\033[94mЗамена {i}: {comment}\033[0m") # a1b2c3d4

""">---|---|---|""" matches, searched = find_file_with_block(root_dirs, old) # e5f6a7b8

""">---|---|---|""" if len(matches) == 0: # c9d0e1f2
""">---|---|---|---|""" searched_list = "\n".join(sorted(set(all_searched))) # a3b4c5d6
""">---|---|---|---|""" print(f"\n\033[91mЗамена {i}: блок не найден\033[0m") # e7f8a9b0
""">---|---|---|---|""" print(f"Искомый блок (repr): {repr(old[:200])}") # c1d2e3f4
""">---|---|---|---|""" for f in searched: # a5b6c7d8
""">---|---|---|---|---|""" try: # e9f0a1b2
""">---|---|---|---|---|---|""" with open(f, 'rb') as ff: # c3d4e5f6
""">---|---|---|---|---|---|---|""" fc = ff.read().replace(b'\r\n', b'\n').decode('utf-8') # a7b8c9d0
""">---|---|---|---|---|---|---|""" if old.replace('\r\n', '\n')[:50] in fc: # e1f2a3b4
""">---|---|---|---|---|---|---|---|""" print(f"  Найден в (частично): {f}") # c5d6e7f8
""">---|---|---|---|---|""" except: # a9b0c1d2
""">---|---|---|---|---|---|""" pass # e3f4a5b6
""">---|---|---|---|""" print(f"Проверено файлов: {len(set(all_searched))}") # c7d8e9f0
""">---|---|---|---|""" return False, f"Замена {i}: блок не найден\nПроверено файлов: {len(set(all_searched))}\n{searched_list}", "" # a1b2c3d4

""">---|---|---|""" if len(matches) > 1: # e5f6a7b8
""">---|---|---|---|""" return False, f"Замена {i}: блок найден в нескольких файлах:\n" + "\n".join(matches), "" # c9d0e1f2

""">---|---|---|""" if not apply_replacement(matches[0], old, new): # a3b4c5d6
""">---|---|---|---|""" return False, f"Замена {i}: не удалось выполнить замену в {matches[0]}", "" # e7f8a9b0

"""---|""" return True, f"Выполнено замен: {len(replacements)}", commit_msg # c1d2e3f4


def paste_files(list_file): # a5b6c7d8
"""---|""" """Читает список файлов из list_file и возвращает склеенное содержимое.""" # e9f0a1b2
"""---|""" if not os.path.exists(list_file): # c3d4e5f6
""">---|---|---|""" return None, f"Файл {list_file} не найден" # a7b8c9d0

"""---|""" with open(list_file, 'r', encoding='utf-8') as f: # e1f2a3b4
""">---|---|---|""" paths = [line.strip() for line in f if line.strip()] # c5d6e7f8

"""---|""" if not paths: # a9b0c1d2
""">---|---|---|""" return None, "Список файлов пуст" # e3f4a5b6

"""---|""" result = [] # c7d8e9f0
"""---|""" for filepath in paths: # a1b2c3d4
""">---|---|---|""" if not os.path.exists(filepath): # e5f6a7b8
""">---|---|---|---|""" return None, f"Файл {filepath} не найден" # c9d0e1f2
""">---|---|---|""" try: # a3b4c5d6
""">---|---|---|---|""" with open(filepath, 'r', encoding='utf-8') as f: # e7f8a9b0
""">---|---|---|---|---|""" content = f.read() # c1d2e3f4
""">---|---|---|---|---|""" filename = os.path.basename(filepath) # a5b6c7d8
""">---|---|---|---|---|""" result.append(f"<<<{filename}> START\n{content.rstrip()}\n<<<{filename}> END") # e9f0a1b2
""">---|---|---|""" except Exception as e: # c3d4e5f6
""">---|---|---|---|""" return None, f"Ошибка чтения {filepath}: {e}" # a7b8c9d0

"""---|""" return "\n".join(result), None # e1f2a3b4


class App: # c5d6e7f8
"""---|""" def __init__(self, root, project_dirs): # a9b0c1d2
""">---|---|---|""" self.root = root # e3f4a5b6
""">---|---|---|""" self.project_dirs = project_dirs # c7d8e9f0
""">---|---|---|""" root.overrideredirect(True) # a1b2c3d4
""">---|---|---|""" root.geometry("+{}+{}".format(root.winfo_screenwidth() - 160, 5)) # e5f6a7b8
""">---|---|---|""" root.attributes('-topmost', True) # c9d0e1f2
""">---|---|---|""" root.configure(bg='SystemButtonFace') # a3b4c5d6

""">---|---|---|""" self.btn_replace = tk.Button(root, text="Замена\nCtrl+Alt+Shift", command=self.on_replace, # e7f8a9b0
""">---|---|---|---|"""                          width=18, height=2) # c1d2e3f4
""">---|---|---|""" self.btn_replace.pack(padx=3, pady=3) # a5b6c7d8
""">---|---|---|""" # Сохраняем исходный цвет кнопки # e9f0a1b2
""">---|---|---|""" self.btn_original_color = self.btn_replace.cget("bg") # c3d4e5f6

""">---|---|---|""" self.status = tk.Label(root, text="v" + PROMPT_HELPER_VERSION, fg="gray", bg='SystemButtonFace') # a7b8c9d0
""">---|---|---|""" self.status.pack() # e1f2a3b4

""">---|---|---|""" self.listener = None # c5d6e7f8
""">---|---|---|""" self.start_hotkeys() # a9b0c1d2

""">---|---|---|""" self.btn_replace.bind('<Button-3>', lambda e: self.root.destroy()) # e3f4a5b6
""">---|---|---|""" self.root.bind('<Button-1>', self.start_move) # c7d8e9f0
""">---|---|---|""" self.root.bind('<B1-Motion>', self.on_move) # a1b2c3d4

"""---|""" def start_move(self, event): # e5f6a7b8
""">---|---|---|""" self.x = event.x # c9d0e1f2
""">---|---|---|""" self.y = event.y # a3b4c5d6

"""---|""" def on_move(self, event): # e7f8a9b0
""">---|---|---|""" deltax = event.x - self.x # c1d2e3f4
""">---|---|---|""" deltay = event.y - self.y # a5b6c7d8
""">---|---|---|""" x = self.root.winfo_x() + deltax # e9f0a1b2
""">---|---|---|""" y = self.root.winfo_y() + deltay # c3d4e5f6
""">---|---|---|""" self.root.geometry("+%s+%s" % (x, y)) # a7b8c9d0

"""---|""" def _make_paste_handler(self, digit): # e1f2a3b4
""">---|---|---|""" return lambda: self.root.after(0, self.on_paste, digit) # c5d6e7f8

"""---|""" def _make_paste_v_handler(self, digit): # a9b0c1d2
""">---|---|---|""" return lambda: self.root.after(0, self.on_paste_v, digit) # e3f4a5b6

"""---|""" def start_hotkeys(self): # c7d8e9f0
""">---|---|---|""" hotkeys = {} # a1b2c3d4
""">---|---|---|""" hotkeys[HOTKEY_REPLACE] = lambda: self.root.after(0, self.on_replace) # e5f6a7b8
""">---|---|---|""" for digit in range(1, 10): # c9d0e1f2
""">---|---|---|---|""" hotkeys[HOTKEY_PASTE.format(digit=digit)] = self._make_paste_handler(digit) # a3b4c5d6
""">---|---|---|---|""" hotkeys[HOTKEY_PASTE_V.format(digit=digit)] = self._make_paste_v_handler(digit) # e7f8a9b0
""">---|---|---|""" self.listener = keyboard.GlobalHotKeys(hotkeys) # c1d2e3f4
""">---|---|---|""" self.listener.start() # a5b6c7d8

"""---|""" def on_replace(self): # e9f0a1b2
""">---|---|---|""" self.status.config(text=f"[{datetime.now().strftime('%H:%M:%S')}] Ctrl+Alt+Shift: чтение буфера...", fg="blue") # c3d4e5f6
""">---|---|---|""" content = pyperclip.paste() # a7b8c9d0
""">---|---|---|""" if not content.strip(): # e1f2a3b4
""">---|---|---|---|""" self.status.config(text=f"[{datetime.now().strftime('%H:%M:%S')}] Ошибка: буфер обмена пуст", fg="red") # c5d6e7f8
""">---|---|---|---|""" print(f"[{datetime.now().strftime('%H:%M:%S')}] Ошибка: буфер обмена пуст") # a9b0c1d2
""">---|---|---|---|""" self.flash_button_red() # e3f4a5b6
""">---|---|---|---|""" return # c7d8e9f0
""">---|---|---|""" success, msg, commit_msg = process_replacements(self.project_dirs, content) # a1b2c3d4
""">---|---|---|""" if success: # e5f6a7b8
""">---|---|---|---|""" if commit_msg: # c9d0e1f2
""">---|---|---|---|---|""" pyperclip.copy(commit_msg) # a3b4c5d6
""">---|---|---|---|---|""" print(f"\n\033[92mКоммит в буфер: {commit_msg}\033[0m\n") # e7f8a9b0
""">---|---|---|---|""" self.status.config(text=f"[{datetime.now().strftime('%H:%M:%S')}] {msg}", fg="green") # c1d2e3f4
""">---|---|---|---|""" self.flash_button_green() # a5b6c7d8
""">---|---|---|""" else: # e9f0a1b2
""">---|---|---|---|""" self.status.config(text=f"[{datetime.now().strftime('%H:%M:%S')}] {msg}", fg="red") # c3d4e5f6
""">---|---|---|---|""" print(f"[{datetime.now().strftime('%H:%M:%S')}] Ошибка: {msg}") # a7b8c9d0
""">---|---|---|---|""" self.flash_button_red() # e1f2a3b4

"""---|""" def on_paste(self, digit): # c5d6e7f8
""">---|---|---|""" list_file = f"f{digit}" # a9b0c1d2
""">---|---|---|""" content, error = paste_files(list_file) # e3f4a5b6
""">---|---|---|""" if error: # c7d8e9f0
""">---|---|---|---|""" self.status.config(text=f"[{datetime.now().strftime('%H:%M:%S')}] {error}", fg="red") # a1b2c3d4
""">---|---|---|---|""" print(f"[{datetime.now().strftime('%H:%M:%S')}] Ошибка: {error}") # e5f6a7b8
""">---|---|---|---|""" self.flash_button_red() # c9d0e1f2
""">---|---|---|---|""" return # a3b4c5d6
""">---|---|---|""" pyperclip.copy(content) # e7f8a9b0
""">---|---|---|""" self.root.clipboard_clear() # c1d2e3f4
""">---|---|---|""" self.root.clipboard_append(content) # a5b6c7d8
""">---|---|---|""" self.root.update() # e9f0a1b2
""">---|---|---|""" with open(list_file, 'r', encoding='utf-8') as f: # c3d4e5f6
""">---|---|---|---|""" files = [line.strip() for line in f if line.strip()] # a7b8c9d0
""">---|---|---|""" print(f"\n\033[92mCtrl+Alt+{digit}: в буфер из {list_file}\033[0m") # e1f2a3b4
""">---|---|---|""" for fn in files: # c5d6e7f8
""">---|---|---|---|""" print(f"  {fn}") # a9b0c1d2
""">---|---|---|""" print() # e3f4a5b6
""">---|---|---|""" self.root.after(100, self._paste_ctrl_v) # c7d8e9f0
""">---|---|---|""" self.status.config(text=f"[{datetime.now().strftime('%H:%M:%S')}] Вставлено из {list_file} ({len(files)} файлов)", fg="green") # a1b2c3d4
""">---|---|---|""" self.flash_button_green() # e5f6a7b8

"""---|""" def _paste_ctrl_v(self): # c9d0e1f2
""">---|---|---|""" import ctypes # a3b4c5d6
""">---|---|---|""" from ctypes import wintypes # e7f8a9b0
""">---|---|---|""" user32 = ctypes.windll.user32 # c1d2e3f4
""">---|---|---|""" VK_CONTROL = 0x11 # a5b6c7d8
""">---|---|---|""" VK_V = 0x56 # e9f0a1b2
""">---|---|---|""" KEYEVENTF_KEYUP = 0x0002 # c3d4e5f6
""">---|---|---|""" user32.keybd_event(VK_CONTROL, 0, 0, 0) # a7b8c9d0
""">---|---|---|""" user32.keybd_event(VK_V, 0, 0, 0) # e1f2a3b4
""">---|---|---|""" user32.keybd_event(VK_V, 0, KEYEVENTF_KEYUP, 0) # c5d6e7f8
""">---|---|---|""" user32.keybd_event(VK_CONTROL, 0, KEYEVENTF_KEYUP, 0) # a9b0c1d2

"""---|""" def on_paste_v(self, digit): # e3f4a5b6
""">---|---|---|""" self.on_paste(digit) # c7d8e9f0

"""---|""" def flash_button_red(self): # a1b2c3d4
""">---|---|---|""" """Мигает кнопкой три раза красным цветом""" # e5f6a7b8
""">---|---|---|""" def flash(count): # c9d0e1f2
""">---|---|---|---|""" if count <= 0: # a3b4c5d6
""">---|---|---|---|---|""" self.btn_replace.config(bg=self.btn_original_color) # e7f8a9b0
""">---|---|---|---|---|""" return # c1d2e3f4
""">---|---|---|---|""" if count % 2 == 1: # a5b6c7d8
""">---|---|---|---|---|""" self.btn_replace.config(bg="red") # e9f0a1b2
""">---|---|---|---|""" else: # c3d4e5f6
""">---|---|---|---|---|""" self.btn_replace.config(bg=self.btn_original_color) # a7b8c9d0
""">---|---|---|---|""" self.root.after(200, flash, count - 1) # e1f2a3b4
        
""">---|---|---|""" flash(6)  # 6 переключений = 3 мигания # c5d6e7f8

"""---|""" def flash_button_green(self): # a9b0c1d2
""">---|---|---|""" """Мигает кнопкой три раза зелёным цветом""" # e3f4a5b6
""">---|---|---|""" def flash(count): # c7d8e9f0
""">---|---|---|---|""" if count <= 0: # a1b2c3d4
""">---|---|---|---|---|""" self.btn_replace.config(bg=self.btn_original_color) # e5f6a7b8
""">---|---|---|---|---|""" return # c9d0e1f2
""">---|---|---|---|""" if count % 2 == 1: # a3b4c5d6
""">---|---|---|---|---|""" self.btn_replace.config(bg="green") # e7f8a9b0
""">---|---|---|---|""" else: # c1d2e3f4
""">---|---|---|---|---|""" self.btn_replace.config(bg=self.btn_original_color) # a5b6c7d8
""">---|---|---|---|""" self.root.after(200, flash, count - 1) # e9f0a1b2
        
""">---|---|---|""" flash(6)  # 6 переключений = 3 мигания # c3d4e5f6

"""---|""" def flash_window(self): # a7b8c9d0
""">---|---|---|""" pass # e1f2a3b4

"""---|""" def on_close(self): # c5d6e7f8
""">---|---|---|""" if self.listener: # a9b0c1d2
""">---|---|---|---|""" self.listener.stop() # e3f4a5b6
""">---|---|---|""" self.root.destroy() # c7d8e9f0


def main(): # a1b2c3d4
"""---|""" parser = argparse.ArgumentParser(description='Помощник для создания промптов и обновления проектов по ответам ИИ') # e5f6a7b8
"""---|""" parser.add_argument('input_file', nargs='?', help='Файл с описанием замен') # c9d0e1f2
"""---|""" parser.add_argument('--dir', action='append', help='Корневая папка проекта (можно указать несколько)') # a3b4c5d6
"""---|""" args = parser.parse_args() # e7f8a9b0

"""---|""" project_dirs = args.dir if args.dir else DEFAULT_DIRS # c1d2e3f4
"""---|""" for d in project_dirs: # a5b6c7d8
""">---|---|---|""" if not os.path.exists(d): # e9f0a1b2
""">---|---|---|---|""" print(f"Ошибка: Папка {d} не найдена") # c3d4e5f6
""">---|---|---|---|""" sys.exit(1) # a7b8c9d0

"""---|""" if args.input_file: # e1f2a3b4
""">---|---|---|""" if not os.path.exists(args.input_file): # c5d6e7f8
""">---|---|---|---|""" print(f"Ошибка: Файл {args.input_file} не найден") # a9b0c1d2
""">---|---|---|---|""" sys.exit(1) # e3f4a5b6

""">---|---|---|""" with open(args.input_file, 'r', encoding='utf-8') as f: # c7d8e9f0
""">---|---|---|---|""" content = f.read() # a1b2c3d4

""">---|---|---|""" success, msg, commit_msg = process_replacements(project_dirs, content) # e5f6a7b8
""">---|---|---|""" if success: # c9d0e1f2
""">---|---|---|---|""" if commit_msg: # a3b4c5d6
""">---|---|---|---|---|""" pyperclip.copy(commit_msg) # e7f8a9b0
""">---|---|---|---|---|""" print(f"\n\033[92mКоммит в буфер: {commit_msg}\033[0m\n") # c1d2e3f4
""">---|---|---|---|""" print(f"Готово: {msg}") # a5b6c7d8
""">---|---|---|""" else: # e9f0a1b2
""">---|---|---|---|""" print(f"Ошибка: {msg}") # c3d4e5f6
""">---|---|---|---|""" sys.exit(1) # a7b8c9d0

"""---|""" print(f"\nPrompt Helper v{PROMPT_HELPER_VERSION}\n") # e1f2a3b4
"""---|""" root = tk.Tk() # c5d6e7f8
"""---|""" app = App(root, project_dirs) # a9b0c1d2
"""---|""" root.mainloop() # e3f4a5b6

if __name__ == '__main__': # c7d8e9f0
"""---|""" main() # a1b2c3d4