#!/bin/bash

# Native compilation script for x86_64 Linux
# Usage: ./build_x86.sh [clean]

# Configuration
CC="gcc"
CFLAGS="-Wall -Wextra -O2 -g -std=c99"   # -g for debugging; remove if not needed
TARGETS="comm_test uart_test can_test"
BUILD_DIR="build_x86"

# Colors for output
RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
NC='\033[0m' # No Color

echo -e "${GREEN}=== x86_64 Native Compilation Script ===${NC}"
echo "Compiler: $CC"
echo "Targets: $TARGETS"
echo ""

# Check if compiler exists
if ! command -v "$CC" &> /dev/null; then
    echo -e "${RED}Error: Compiler '$CC' not found.${NC}"
    echo "Please install GCC: sudo apt install build-essential"
    exit 1
fi

# Create build directory
mkdir -p "$BUILD_DIR"

# Clean build if requested
if [ "$1" = "clean" ]; then
    echo -e "${YELLOW}Cleaning build directory...${NC}"
    rm -rf "$BUILD_DIR"
    rm -f *.o
    echo -e "${GREEN}Clean completed.${NC}"
    exit 0
fi

# Function to compile a target
compile_target() {
    local src=$1
    local target=$2

    echo -e "${YELLOW}Compiling $src -> $target...${NC}"

    "$CC" $CFLAGS -o "$BUILD_DIR/$target" "$src"

    if [ $? -eq 0 ]; then
        echo -e "${GREEN}✓ Successfully compiled $target${NC}"

        # Show file info
        file "$BUILD_DIR/$target"
        echo -e "  Size: $(du -h "$BUILD_DIR/$target" | cut -f1)"
    else
        echo -e "${RED}✗ Failed to compile $target${NC}"
        return 1
    fi
    echo ""
}

# Compile all targets
echo -e "${GREEN}Starting compilation...${NC}"
echo ""

compile_target "comm_test.c" "comm_test"
compile_target "uart_test.c" "uart_test"
compile_target "can_test.c" "can_test"

# Create tarball for backup or local use
echo -e "${YELLOW}Creating local build package...${NC}"
tar -czf "x86_build_$(date +%Y%m%d_%H%M%S).tar.gz" -C "$BUILD_DIR" $TARGETS
echo -e "${GREEN}✓ Local build package created${NC}"

# Show summary
echo ""
echo -e "${GREEN}=== Build Summary ===${NC}"
echo "Build directory: $BUILD_DIR"
echo "Files created:"
for target in $TARGETS; do
    if [ -f "$BUILD_DIR/$target" ]; then
        echo -e "  - $BUILD_DIR/$target ($(du -h "$BUILD_DIR/$target" | cut -f1))"
    fi
done

echo ""
echo -e "${GREEN}Build completed successfully!${NC}"