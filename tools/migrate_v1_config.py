#!/usr/bin/env python3
"""Create include/config.h for 2.x from a v1.x config.h.

usage: python3 tools/migrate_v1_config.py path/to/old/config.h [include/config.h]

Copies WiFi, MQTT and OTA settings across. Nothing is printed except which
settings were found, so passwords do not end up in a terminal log.
"""
import re
import sys


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    old_path = sys.argv[1]
    new_path = sys.argv[2] if len(sys.argv) > 2 else "include/config.h"
    defines = {}
    with open(old_path, encoding="utf-8") as f:
        for line in f:
            m = re.match(r"\s*#define\s+(\w+)\s+(.*?)\s*(?://.*)?$", line)
            if m:
                defines[m.group(1)] = m.group(2).strip()

    def text(name, default):
        return defines.get(name, default)

    host = defines.get("MQTT_HOST")
    if host is None and "MQTT_HOST_IP" in defines:   # v1.x: 192, 168, 1, 10
        host = '"' + ".".join(p.strip() for p in defines["MQTT_HOST_IP"].split(",")) + '"'
    if host is None:
        host = '"192.168.1.10"'

    out = f"""// Created by tools/migrate_v1_config.py. Ignored by git.
#pragma once

#define WIFI_SSID      {text("WIFI_SSID", '"your-wifi-name"')}
#define WIFI_PASSWORD  {text("WIFI_PASSWORD", '"your-wifi-password"')}
#define WIFI_HOSTNAME  {text("WIFI_HOSTNAME", '"z906"')}

#define MQTT_HOST      {host}
#define MQTT_PORT      {text("MQTT_PORT", "1883")}
#define MQTT_USER      {text("MQTT_USER", '"mqtt-user"')}
#define MQTT_PASSWORD  {text("MQTT_PASSWORD", '"mqtt-password"')}

#define OTA_PASSWORD   {text("OTA_PASSWORD", '"choose-a-password"')}
"""
    with open(new_path, "w", encoding="utf-8") as f:
        f.write(out)
    wanted = ["WIFI_SSID", "WIFI_PASSWORD", "WIFI_HOSTNAME", "MQTT_PORT", "MQTT_USER", "MQTT_PASSWORD", "OTA_PASSWORD"]
    found = [n for n in wanted if n in defines] + (["MQTT_HOST"] if ("MQTT_HOST" in defines or "MQTT_HOST_IP" in defines) else [])
    missing = [n for n in wanted if n not in defines]
    print(f"wrote {new_path}: copied {len(found)} settings" + (f", not found: {', '.join(missing)}" if missing else ""))


if __name__ == "__main__":
    main()
