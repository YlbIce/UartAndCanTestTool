#!/bin/bash

# Cross-compilation script for ARM Linux
# Usage: ./build_arm.sh [clean]

# Configuration
CC="/opt/arm-linux-gnueabihf/bin/arm-linux-gnueabihf-gcc"
CFLAGS="-Wall -Wextra -O2 -static -std=c99"
TARGETS="comm_test uart_test can_test"
BUILD_DIR="build_arm"

# Colors for output
RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
NC='\033[0m' # No Color

echo -e "${GREEN}=== ARM Cross-Compilation Script ===${NC}"
echo "Cross-compiler: $CC"
echo "Targets: $TARGETS"
echo ""

# Check if cross-compiler exists
if [ ! -f "$CC" ]; then
    echo -e "${RED}Error: Cross-compiler not found at $CC${NC}"
    echo "Please ensure the ARM toolchain is installed and the path is correct."
    exit 1
fi

# Create build directory
mkdir -p $BUILD_DIR

# Clean build if requested
if [ "$1" = "clean" ]; then
    echo -e "${YELLOW}Cleaning build directory...${NC}"
    rm -rf $BUILD_DIR
    rm -f *.o
    echo -e "${GREEN}Clean completed.${NC}"
    exit 0
fi

# Function to compile a target
compile_target() {
    local src=$1
    local target=$2

    echo -e "${YELLOW}Compiling $src -> $target...${NC}"

    $CC $CFLAGS -o $BUILD_DIR/$target $src

    if [ $? -eq 0 ]; then
        echo -e "${GREEN}✓ Successfully compiled $target${NC}"

        # Show file info
        file $BUILD_DIR/$target
        echo -e "  Size: $(du -h $BUILD_DIR/$target | cut -f1)"
    else
        echo -e "${RED}✗ Failed to compile $target${NC}"
        return 1
    fi
    echo ""
}

# Compile all targets
echo -e "${GREEN}Starting compilation...${NC}"
echo ""

# Compile comm_test (integrated version)
compile_target "comm_test.c" "comm_test"

# Compile uart_test (standalone version)
compile_target "uart_test.c" "uart_test"

# Compile can_test (standalone version)
compile_target "can_test.c" "can_test"

# Create tarball for deployment
echo -e "${YELLOW}Creating deployment package...${NC}"
tar -czf "arm_build_$(date +%Y%m%d_%H%M%S).tar.gz" -C $BUILD_DIR $TARGETS
echo -e "${GREEN}✓ Deployment package created${NC}"

# Show summary
echo ""
echo -e "${GREEN}=== Build Summary ===${NC}"
echo "Build directory: $BUILD_DIR"
echo "Files created:"
for target in $TARGETS; do
    if [ -f "$BUILD_DIR/$target" ]; then
        echo -e "  - $BUILD_DIR/$target ($(du -h $BUILD_DIR/$target | cut -f1))"
    fi
done

# Instructions for deployment
echo ""
echo -e "${YELLOW}=== Deployment Instructions ===${NC}"
echo "1. Copy the binaries to your ARM device:"
echo "   scp $BUILD_DIR/* root@<device-ip>:/usr/local/bin/"
echo ""
echo "2. On the ARM device, make them executable:"
echo "   chmod +x /usr/local/bin/uart_test"
echo "   chmod +x /usr/local/bin/can_test"
echo ""
echo "3. Test the programs on the ARM device"
echo ""

echo -e "${GREEN}Build completed successfully!${NC}"