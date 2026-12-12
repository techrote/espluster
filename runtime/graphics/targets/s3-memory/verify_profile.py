#!/usr/bin/env python3
"""Check expanded SDK configuration against an explicit conditional profile.

This is a build observation, never board detection or clock measurement.
"""
import argparse
import hashlib
import json
from pathlib import Path
import re

def check(profile, text):
    config={}
    for line in text.splitlines():
        m=re.fullmatch(r'(CONFIG_[A-Z0-9_]+)=(.*)',line)
        if m:config[m[1]]=m[2].strip('"')
    errors=[]
    def expect(key,value):
        if config.get(key)!=str(value):errors.append(f"{key}: expected {value}, observed {config.get(key)!r}")
    expect("CONFIG_IDF_TARGET","esp32s3")
    if profile["mode"]=="none":
        if config.get("CONFIG_SPIRAM")=="y":errors.append("control unexpectedly enables PSRAM")
    else:
        expect("CONFIG_SPIRAM","y")
        expect("CONFIG_SPIRAM_MODE_"+("QUAD" if profile["mode"]=="quad" else "OCT"),"y")
        expect("CONFIG_SPIRAM_SPEED",profile["psram_mhz"])
        expect("CONFIG_SPIRAM_MEMTEST","y")
    expect("CONFIG_ESPTOOLPY_FLASHFREQ_"+str(profile["flash_mhz"])+"M","y")
    # v5.5.1 esptool_py/Kconfig.projbuild deliberately stores an 80 MHz ROM
    # boot header for the 120 MHz runtime selection. Validate both identities.
    boot_mhz=min(profile["flash_mhz"],80)
    expect("CONFIG_ESPTOOLPY_FLASHFREQ",str(boot_mhz)+"m")
    if profile.get("idf_experimental_required"):expect("CONFIG_IDF_EXPERIMENTAL_FEATURES","y")
    if profile.get("temperature_tuning_required"):expect("CONFIG_SPIRAM_TIMING_TUNING_POINT_VIA_TEMPERATURE_SENSOR","y")
    if config.get("CONFIG_ESPTOOLPY_OCT_FLASH")=="y":errors.append("These profiles require quad flash; octal flash is a distinct hardware profile")
    expect("CONFIG_ESP_CONSOLE_NONE","y")
    expect("CONFIG_LOG_DEFAULT_LEVEL","0")
    return errors

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("profile")
    parser.add_argument("sdkconfig",type=Path)
    parser.add_argument("--output",type=Path)
    args=parser.parse_args()
    source=Path(__file__).with_name("profiles.json")
    profiles=json.loads(source.read_text())
    profile=next((x for x in profiles["profiles"] if x["id"]==args.profile),None)
    if profile is None:parser.error("unknown profile")
    data=args.sdkconfig.read_bytes();errors=check(profile,data.decode())
    result={"profile":profile,"sdkconfig_sha256":hashlib.sha256(data).hexdigest(),
        "status":"fail" if errors else "pass","errors":errors,"measurement_class":"compiled_target_configuration",
        "flash_runtime_requested_mhz":profile["flash_mhz"],"flash_boot_header_mhz":min(profile["flash_mhz"],80),
        "requested_clock_is_measured_clock":False,"physical_qualification":False}
    text=json.dumps(result,indent=2)+"\n"
    if args.output:args.output.write_text(text)
    print(text,end="")
    raise SystemExit(bool(errors))
if __name__=="__main__":main()
