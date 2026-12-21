# Host-side tests for the protocol core. Needs only g++.
CXX ?= g++
CXXFLAGS ?= -std=c++17 -O1 -g -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=undefined

test: test_core test_mqtt
	./test_core
	./test_mqtt

test_core: sim/test_core.cpp sim/sim.h ../src/z906_core.cpp ../src/z906_core.h
	$(CXX) $(CXXFLAGS) sim/test_core.cpp ../src/z906_core.cpp -o $@

# ArduinoJson is header-only; PlatformIO downloads it on the first `pio run`
ARDUINOJSON ?= ../.pio/libdeps/esp32dev/ArduinoJson/src

test_mqtt: sim/test_mqtt.cpp ../src/ha_mqtt.cpp ../src/z906_core.cpp stubs/*.h
	$(CXX) $(CXXFLAGS) -Wno-maybe-uninitialized -DARDUINOJSON_ENABLE_ARDUINO_STRING=1 -I stubs -isystem $(ARDUINOJSON) sim/test_mqtt.cpp ../src/ha_mqtt.cpp ../src/z906_core.cpp -o $@

clean:
	rm -f test_core test_mqtt

.PHONY: test clean
