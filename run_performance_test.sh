#!/bin/bash
# Performance test runner for ejfat_iceoryx

set -e

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BUILD_DIR="$SCRIPT_DIR/build/build/Release"
IOX_ROUDI="$HOME/.conan2/p/b/iceor975b2827f031b/b/build/Release/iox-roudi"

# Colors for output
RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
NC='\033[0m' # No Color

echo "======================================"
echo "  ejfat_iceoryx Performance Test"
echo "======================================"
echo

# Check if test executable exists
if [ ! -f "$BUILD_DIR/test_throughput" ]; then
    echo -e "${RED}Error: test_throughput not found${NC}"
    echo "Please build first:"
    echo "  cd $SCRIPT_DIR"
    echo "  cmake --build build/build/Release"
    exit 1
fi

# Check if iox-roudi is running
if ! pgrep -x "iox-roudi" > /dev/null; then
    echo -e "${YELLOW}Warning: iox-roudi is not running${NC}"
    echo
    echo "Starting iox-roudi in background..."

    if [ -f "$IOX_ROUDI" ]; then
        # Start iox-roudi in background and redirect output
        nohup "$IOX_ROUDI" > /tmp/iox-roudi-perf.log 2>&1 &
        ROUDI_PID=$!
        echo "Started iox-roudi (PID: $ROUDI_PID)"
        echo "Log file: /tmp/iox-roudi-perf.log"

        # Wait for RouDi to be ready
        echo -n "Waiting for RouDi to initialize..."
        for i in {1..30}; do
            if grep -q "RouDi is ready" /tmp/iox-roudi-perf.log 2>/dev/null; then
                echo -e " ${GREEN}ready!${NC}"
                break
            fi
            echo -n "."
            sleep 0.5
        done
        echo

        # Flag to stop RouDi on exit
        STOP_ROUDI_ON_EXIT=1
    else
        echo -e "${RED}Error: iox-roudi not found at: $IOX_ROUDI${NC}"
        echo "Please check your Conan installation"
        exit 1
    fi
else
    echo -e "${GREEN}✓${NC} iox-roudi is running"
    STOP_ROUDI_ON_EXIT=0
fi

echo

# Function to cleanup on exit
cleanup() {
    if [ "$STOP_ROUDI_ON_EXIT" = "1" ]; then
        echo
        echo "Stopping iox-roudi..."
        if [ -n "$ROUDI_PID" ]; then
            kill $ROUDI_PID 2>/dev/null || true
        else
            pkill -x iox-roudi 2>/dev/null || true
        fi
    fi
}

trap cleanup EXIT

# Run the performance test
echo "======================================"
echo "  Running Performance Tests"
echo "======================================"
echo
echo "This will take several minutes..."
echo "Testing message sizes: 256B, 1KB, 4KB, 16KB, 64KB"
echo "Messages per test: 10,000"
echo
echo "Press Ctrl+C to abort"
echo
sleep 2

cd "$SCRIPT_DIR"
"$BUILD_DIR/test_throughput"

EXIT_CODE=$?

echo
echo "======================================"
echo "  Test Complete"
echo "======================================"

if [ $EXIT_CODE -eq 0 ]; then
    echo -e "${GREEN}All performance tests completed successfully${NC}"
else
    echo -e "${RED}Some tests failed (exit code: $EXIT_CODE)${NC}"
fi

exit $EXIT_CODE
