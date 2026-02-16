/**
 * ตัวอย่างโค้ด: อ่าน slot 11 แล้วทำ HMAC โดยใช้ key จาก slot 10
 * ข้อความที่ใช้ HMAC = ข้อมูล 16 bytes ที่อ่านจาก slot 11
 *
 * ใช้กับ CryptoAuthLib (gabrielnotman), ATECC608B, I2C SDA=8, SCL=9, address 0xC0
 * Data zone ต้อง LOCKED แล้วถึงจะอ่าน slot ได้
 */
#include <Arduino.h>
#include <Wire.h>
#include <cstring>
#include "cryptoauthlib.h"

#define I2C_SDA  8
#define I2C_SCL  9
#define SLOT_KEY  10   // slot ที่เก็บ HMAC key
#define SLOT_ID   11   // slot ที่เก็บ ID (16 bytes)

void usecode_read_slot11_and_hmac() {
    Wire.begin(I2C_SDA, I2C_SCL);

    ATCAIfaceCfg cfg = cfg_ateccx08a_i2c_default;
    cfg.devtype = ATECC608A;
    cfg.iface.atcai2c.slave_address = 0xC0;
    cfg.iface.atcai2c.bus = 0;
    cfg.iface.atcai2c.baud = 400000;
    cfg.wake_delay = 3000;
    cfg.rx_retries = 20;

    ATCA_STATUS status = atcab_init(&cfg);
    if (status != ATCA_SUCCESS) {
        Serial.printf("Init failed: %d\n", status);
        return;
    }

    // ----- 1) อ่าน slot 11 (16 bytes) -----
    uint8_t slot11_data[16];
    status = atcab_read_bytes_zone(ATCA_ZONE_DATA, SLOT_ID, 0, slot11_data, 16);
    if (status != ATCA_SUCCESS) {
        Serial.printf("Read slot 11 failed: %d (Data zone must be locked)\n", status);
        atcab_release();
        return;
    }
    Serial.print("Slot 11 (hex): ");
    for (int i = 0; i < 16; i++) Serial.printf("%02X ", slot11_data[i]);
    Serial.println();
    Serial.print("Slot 11 (ASCII): ");
    for (int i = 0; i < 16; i++) Serial.write(slot11_data[i]);
    Serial.println();

    // ----- 2) HMAC-SHA256: key จาก slot 10, message = ข้อมูลจาก slot 11 -----
    uint8_t hmac_digest[32];
    status = atcab_sha_hmac(
        slot11_data,
        16,
        SLOT_KEY,
        hmac_digest,
        SHA_MODE_TARGET_OUT_ONLY
    );
    if (status != ATCA_SUCCESS) {
        Serial.printf("HMAC failed: %d\n", status);
        atcab_release();
        return;
    }
    Serial.print("HMAC-SHA256(slot11, key=slot10): ");
    for (int i = 0; i < 32; i++) Serial.printf("%02X", hmac_digest[i]);
    Serial.println();

    atcab_release();
}

void setup() {
    Serial.begin(115200);
    delay(500);
    usecode_read_slot11_and_hmac();
}

void loop() {
    delay(10000);
}
