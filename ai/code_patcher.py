#!/usr/bin/env python3
# БЛОК 1 СТАРТ - Импорты
import sys
import re
import os
from pathlib import Path
# БЛОК 1 КОНЕЦ

# БЛОК 2 СТАРТ - Функция чтения блоков из файла
def read_blocks(filename):
    blocks = []
    with open(filename, 'r') as f:
        content = f.read()
    
    pattern = r'// БЛОК \d+ СТАРТ\n(.*?)// БЛОК \d+ КОНЕЦ'
    matches = re.findall(pattern, content, re.DOTALL)
    
    for match in matches:
        blocks.append(match.strip())
    
    return blocks
# БЛОК 2 КОНЕЦ

# БЛОК 3 СТАРТ - Функция поиска позиций вставки
def find_insert_positions(content):
    positions = []
    pattern = r'// БЛОК \d+ СТАРТ\n.*?// БЛОК \d+ КОНЕЦ'
    matches = re.finditer(pattern, content, re.DOTALL)
    
    for match in matches:
        start = match.start()
        end = match.end()
        positions.append((start, end))
    
    return positions
# БЛОК 3 КОНЕЦ

# БЛОК 4 СТАРТ - Функция замены блоков
def replace_blocks(main_content, blocks):
    pattern = r'// БЛОК \d+ СТАРТ\n.*?// БЛОК \d+ КОНЕЦ'
    result = main_content
    matches = list(re.finditer(pattern, main_content, re.DOTALL))
    
    # Заменяем с конца, чтобы индексы не сдвигались
    for i, match in enumerate(reversed(matches)):
        if i < len(blocks):
            block_num = i + 1
            new_block = f"// БЛОК {block_num} СТАРТ\n{blocks[i]}\n// БЛОК {block_num} КОНЕЦ"
            result = result[:match.start()] + new_block + result[match.end():]
    
    return result
# БЛОК 4 КОНЕЦ

# БЛОК 5 СТАРТ - Функция добавления новых блоков
def append_blocks(main_content, blocks, existing_positions):
    result = main_content
    
    # Находим последний блок
    if existing_positions:
        last_end = existing_positions[-1][1]
        insert_pos = last_end
    else:
        # Если блоков нет, вставляем в начало
        insert_pos = 0
    
    # Добавляем недостающие блоки
    current_blocks = len(existing_positions)
    if current_blocks < len(blocks):
        result = result[:insert_pos]
        for i in range(current_blocks, len(blocks)):
            result += f"\n// БЛОК {i+1} СТАРТ\n{blocks[i]}\n// БЛОК {i+1} КОНЕЦ\n"
        result += main_content[insert_pos:]
    
    return result
# БЛОК 5 КОНЕЦ

# БЛОК 6 СТАРТ - Основная функция
def main():
    if len(sys.argv) != 3:
        print("Использование: python insert_blocks.py <файл_с_блоками> <main.cpp>")
        sys.exit(1)
    
    blocks_file = sys.argv[1]
    main_file = sys.argv[2]
    
    if not os.path.exists(blocks_file):
        print(f"Ошибка: файл {blocks_file} не найден")
        sys.exit(1)
    
    if not os.path.exists(main_file):
        print(f"Ошибка: файл {main_file} не найден")
        sys.exit(1)
    
    // Читаем блоки из входного файла
    blocks = read_blocks(blocks_file)
    if not blocks:
        print("Предупреждение: блоки не найдены")
        return
    
    // Читаем main.cpp
    with open(main_file, 'r') as f:
        main_content = f.read()
    
    // Находим существующие блоки
    existing_positions = find_insert_positions(main_content)
    
    // Обновляем блоки
    if existing_positions:
        result = replace_blocks(main_content, blocks)
    else:
        result = append_blocks(main_content, blocks, existing_positions)
    
    // Сохраняем результат
    with open(main_file, 'w') as f:
        f.write(result)
    
    print(f"Успешно обработано: {len(blocks)} блоков")
# БЛОК 6 КОНЕЦ

# БЛОК 7 СТАРТ - Точка входа
if __name__ == "__main__":
    main()
# БЛОК 7 КОНЕЦ
