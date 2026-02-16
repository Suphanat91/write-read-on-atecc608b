"""
แพตช์ CryptoAuthLib HAL สำหรับ ESP32 Arduino:
ใน hal_i2c_wake ใช้ endTransmission(true) แทน false
เพื่อส่ง STOP หลัง wake → ESP32 Wire จะไม่ร้อง "Repeated Start address mismatch"
"""
import os
Import("env")

def patch_crypto_hal(env):
    pioenv = env.get("PIOENV", "esp32-s3-devkitm-1")
    proj = env["PROJECT_DIR"]
    path = os.path.join(proj, ".pio", "libdeps", pioenv, "CryptoAuthLib", "src", "hal", "i2c_arduino.cpp")
    if not os.path.isfile(path):
        print("patch_wake_i2c: file not found (run pio run once to fetch lib): %s" % path)
        return
    with open(path, "r", encoding="utf-8") as f:
        content = f.read()
    old = "Wire.beginTransmission(0x00);\n    Wire.endTransmission(false);"
    new = "Wire.beginTransmission(0x00);\n    Wire.endTransmission(true);  // true = STOP (fix ESP32 Repeated Start)"
    if old not in content and new in content:
        return  # already patched
    if old not in content:
        print("patch_wake_i2c: pattern not found, skip")
        return
    content = content.replace(old, new, 1)
    with open(path, "w", encoding="utf-8") as f:
        f.write(content)
    print("patch_wake_i2c: patched %s" % path)

# รันก่อน build (ทุกครั้งที่โหลด env)
patch_crypto_hal(env)
