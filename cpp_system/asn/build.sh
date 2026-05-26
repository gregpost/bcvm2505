#!/bin/bash
# Build script for ASN Simulator

# ============================================================
# Проверка и вывод необходимых зависимостей
# ============================================================
echo "🔍 Checking required dependencies..."
echo ""

MISSING_PKGS=()
FOUND_PKGS=()

check_pkg() {
    if dpkg -l "$1" &> /dev/null || rpm -q "$1" &> /dev/null 2>&1; then
        FOUND_PKGS+=("$1")
    else
        MISSING_PKGS+=("$1")
    fi
}

check_cmd() {
    if command -v "$1" &> /dev/null; then
        return 0
    else
        return 1
    fi
}

# Базовые инструменты
echo "--- Base build tools ---"
for cmd in cmake make g++ gcc; do
    if check_cmd "$cmd"; then
        echo "  ✅ $cmd found: $(command -v $cmd)"
    else
        echo "  ❌ $cmd not found"
        case "$cmd" in
            cmake) MISSING_PKGS+=("cmake") ;;
            make)  MISSING_PKGS+=("make") ;;
            g++)   MISSING_PKGS+=("g++") ;;
            gcc)   MISSING_PKGS+=("gcc") ;;
        esac
    fi
done

# Генераторы сборки
echo ""
echo "--- Build generators (at least one required) ---"
if check_cmd ninja; then
    echo "  ✅ ninja found: $(command -v ninja)"
elif check_cmd mingw32-make; then
    echo "  ✅ mingw32-make found"
else
    echo "  ⚠️  ninja not found (optional, speeds up build)"
    MISSING_PKGS+=("ninja-build")
fi

# ARM кросс-компилятор
echo ""
echo "--- ARM cross-compiler (for --arm flag) ---"
ARM_FOUND=false
if check_cmd arm-linux-gnueabihf-g++; then
    echo "  ✅ arm-linux-gnueabihf-g++ found: $(command -v arm-linux-gnueabihf-g++)"
    ARM_FOUND=true
elif check_cmd arm-none-linux-gnueabihf-g++; then
    echo "  ✅ arm-none-linux-gnueabihf-g++ found: $(command -v arm-none-linux-gnueabihf-g++)"
    ARM_FOUND=true
else
    echo "  ⚠️  ARM cross-compiler not found"
    echo "     Install: g++-arm-linux-gnueabihf (Debian/Ubuntu) or arm-none-linux-gnueabihf toolchain"
    MISSING_PKGS+=("g++-arm-linux-gnueabihf")
fi

# Итоги
echo ""
echo "============================================"
if [ ${#MISSING_PKGS[@]} -eq 0 ]; then
    echo "✅ All required dependencies found!"
else
    echo "⚠️  Missing packages detected. Install commands:"
    echo ""
    if command -v apt &> /dev/null; then
        echo "  sudo apt update"
        echo "  sudo apt install -y ${MISSING_PKGS[*]}"
    elif command -v dnf &> /dev/null; then
        echo "  sudo dnf install -y ${MISSING_PKGS[*]}"
    elif command -v yum &> /dev/null; then
        echo "  sudo yum install -y ${MISSING_PKGS[*]}"
    elif command -v pacman &> /dev/null; then
        echo "  sudo pacman -S --noconfirm ${MISSING_PKGS[*]}"
    else
        echo "  Please install: ${MISSING_PKGS[*]}"
    fi
    echo ""
    echo "============================================"
fi
echo ""

SRC_DIR=$(pwd)
BUILD_DIR="../../build/asn"

if [[ "$1" == "--arm" ]]; then
    echo "🔧 Setting up ARM (gnueabihf) cross-compilation..."
    
    # Pre-check for arm compiler (support both generic arm-linux-gnueabihf and official arm-none-linux-gnueabihf)
    ARM_GXX=""
    ARM_GCC=""
    if command -v arm-linux-gnueabihf-g++ &> /dev/null; then
        ARM_GXX="arm-linux-gnueabihf-g++"
        ARM_GCC="arm-linux-gnueabihf-gcc"
    elif command -v arm-none-linux-gnueabihf-g++ &> /dev/null; then
        ARM_GXX="arm-none-linux-gnueabihf-g++"
        ARM_GCC="arm-none-linux-gnueabihf-gcc"
    fi

    if [[ -z "$ARM_GXX" ]]; then
        echo "❌ Error: Neither arm-linux-gnueabihf-g++ nor arm-none-linux-gnueabihf-g++ compiler is found in PATH."
        exit 1
    fi
    
    export CC="$ARM_GCC"
    export CXX="$ARM_GXX"
    rm -rf "$BUILD_DIR"
else
    if [ -z "$CXX" ] && ! command -v g++ &> /dev/null; then
        if [ -d "$HOME/miniconda3/bin" ]; then
            export PATH="$HOME/miniconda3/bin:$PATH"
            if [ -x "$HOME/miniconda3/bin/x86_64-conda-linux-gnu-g++" ]; then
                export CC="$HOME/miniconda3/bin/x86_64-conda-linux-gnu-gcc"
                export CXX="$HOME/miniconda3/bin/x86_64-conda-linux-gnu-g++"
            fi
        fi
    fi
fi

echo "--- Build Environment ---"
echo "Effective CXX: ${CXX:-$(command -v g++ || echo 'Not found')}"
echo "Effective CC: ${CC:-$(command -v gcc || echo 'Not found')}"
echo "------------------------"

mkdir -p "$BUILD_DIR"
cd "$BUILD_DIR" || exit

declare -a CMAKE_OPTS=()
if [[ "$1" == "--arm" ]]; then
    CMAKE_OPTS=(-DCMAKE_SYSTEM_NAME=Linux -DCMAKE_SYSTEM_PROCESSOR=arm -DCMAKE_C_COMPILER="$ARM_GCC" -DCMAKE_CXX_COMPILER="$ARM_GXX")
    
    IS_WINDOWS=false
    if [[ "$OSTYPE" == "msys" || "$OSTYPE" == "cygwin" || "$OS" == "Windows_NT" || -n "$WINDIR" || "$(uname)" =~ "MINGW" || "$(uname)" =~ "MSYS" ]]; then
        IS_WINDOWS=true
    fi

    if [[ "$IS_WINDOWS" == "true" ]]; then
        if command -v ninja &> /dev/null || command -v ninja.exe &> /dev/null; then
            CMAKE_OPTS+=(-G "Ninja")
        elif command -v mingw32-make &> /dev/null || command -v mingw32-make.exe &> /dev/null; then
            CMAKE_OPTS+=(-G "MinGW Makefiles")
        elif command -v make &> /dev/null || command -v make.exe &> /dev/null; then
            CMAKE_OPTS+=(-G "Unix Makefiles")
        else
            # Default to Ninja if on Windows which is guaranteed to be in the toolchain PATH
            CMAKE_OPTS+=(-G "Ninja")
        fi
    fi
fi

echo "Configuring project with: cmake ${CMAKE_OPTS[@]} \"$SRC_DIR\""
cmake "${CMAKE_OPTS[@]}" "$SRC_DIR"

echo "Building project..."
cmake --build .

echo "Locating build binary..."
FOUND_BINARY=""
if [ -f "asn_simulator" ]; then
    FOUND_BINARY="asn_simulator"
elif [ -f "Debug/asn_simulator.exe" ]; then
    FOUND_BINARY="Debug/asn_simulator.exe"
elif [ -f "Release/asn_simulator.exe" ]; then
    FOUND_BINARY="Release/asn_simulator.exe"
elif [ -f "Debug/asn_simulator" ]; then
    FOUND_BINARY="Debug/asn_simulator"
elif [ -f "Release/asn_simulator" ]; then
    FOUND_BINARY="Release/asn_simulator"
elif [ -f "asn_simulator.exe" ]; then
    FOUND_BINARY="asn_simulator.exe"
fi

if [ -n "$FOUND_BINARY" ]; then
    echo "Found compiled binary: $FOUND_BINARY"
    cp "$FOUND_BINARY" "$SRC_DIR/asn_simulator"
    if [[ "$1" == "--arm" ]]; then
        cp "$FOUND_BINARY" "$SRC_DIR/asn_simulator_arm"
    fi
else
    echo "❌ Error: Compiled binary asn_simulator not found in build directory!"
    exit 1
fi
