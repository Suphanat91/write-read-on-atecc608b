
// โค้ดเขียนเเละอ่านกลับมาได้ slot 10 and 11


/**
 * ATECC608B: ตั้ง SlotConfig → Lock Config → เขียน Key ลง slot
 * ใช้ CryptoAuthLib แบบ Arduino (gabrielnotman)
 *
 * ลำดับขั้นตอน (ทำครั้งเดียวเมื่อชิปยังไม่ lock):
 *   1. ตั้งค่า SlotConfig ให้อนุญาตเขียน Key (Data slot / ECC Private)
 *   2. atcab_write_config_zone() เขียน Config Zone
 *   3. atcab_lock_config_zone() — หลัง Lock แล้วแก้ Config ไม่ได้ตลอดกาล
 *   4. เขียน Key/Data ลง slot ด้วย atcab_write_bytes_zone
 */
#include <Arduino.h>
#include <Wire.h>
#include <cstring>
#include "cryptoauthlib.h"

#define I2C_SDA  8
#define I2C_SCL  9

// Key 32 bytes
static const uint8_t KEY_32[32] = {
    0x4F, 0xA2, 0x19, 0x7D, 0xC3, 0x88, 0x5E, 0x01,
    0xB4, 0x6A, 0xD9, 0x2F, 0x90, 0xEE, 0x73, 0x14,
    0x8C, 0x57, 0xA0, 0x3B, 0x69, 0xF1, 0x24, 0xCD,
    0xE8, 0x05, 0x92, 0x7A, 0x1D, 0xBF, 0x30, 0x66
};

#define SLOT_DATA     10   // Data slot (เขียน/อ่าน plain ได้)
#define SLOT_ID_11    11   // Data slot สำหรับ ID "TH-GISTDA-DRONE3"

// 16 bytes: "TH-GISTDA-DRONE3" = 54 48 2D 47 49 53 54 44 41 2D 44 52 4F 4E 45 33
static const uint8_t DRONE_ID_SLOT11[16] = {
    0x54, 0x48, 0x2D, 0x47, 0x49, 0x53, 0x54, 0x44,
    0x41, 0x2D, 0x44, 0x52, 0x4F, 0x4E, 0x45, 0x33
};

// SlotConfig ใน Config Zone: bytes 64–95 = slot 0–15 (2 bytes/slot)
// ตำแหน่ง: config_buf[64 + slot*2] = Byte0, config_buf[64 + slot*2 + 1] = Byte1
#define SLOTCONFIG_OFFSET  64
#define SLOTCONFIG(slot)  (SLOTCONFIG_OFFSET + (slot) * 2)

/*
 * SlotConfig ใช้ได้กับทุก slot (0–15). นอกจาก SLOT_DATA (10) และ SLOT_ID_11 (11) แล้ว
 * สามารถตั้งค่าสำหรับ slot อื่นได้เช่นกัน โดยแก้ config_buf[SLOTCONFIG(slot)+0/1].
 *
 * ค่าที่ใช้บ่อย (Byte0, Byte1) จากคู่มือ ATECC608:
 * ┌─────────────────────────────────────────────────────────────────────────┐
 * │ 0x83 0x20  Data – Clear Read + Always Write (เขียน/อ่าน plain ได้)        │
 * │ 0x87 0x20  ECC Private Key – รับ PrivWrite, Slot เป็น Secret (No Read)   │
 * │ 0x8F 0x20  Data – Clear Read, No Write (อ่านได้อย่างเดียว)               │
 * │ 0xC7 0x20  AES Key – Secret, Clear Write (ใช้กับ AES/HMAC ได้)          │
 * │ 0xAF 0x20  ECC Private – Internal Sign only (เซ็นแบบ internal)           │
 * └─────────────────────────────────────────────────────────────────────────┘
 * Byte0 ควบคุม ReadKey/WriteConfig/Secret; Byte1 ควบคุม Lockable/ฟีเจอร์เพิ่ม
 * รายละเอียด bit ดูได้จาก ATECC608B Data Sheet ตาราง SlotConfig.
 */

// ตั้งเป็น 1 เมื่อต้องการรันขั้นตอน 1–3 (เขียน Config + Lock) แล้วเขียน Key
// ตั้งเป็น 0 ถ้า Lock Config ไปแล้ว แค่รันเพื่อเขียน Key อย่างเดียว
#define PROVISION_CONFIG_AND_LOCK  1

void setup() {
    Serial.begin(115200);
    delay(500);

    Wire.begin(I2C_SDA, I2C_SCL);

    ATCAIfaceCfg cfg = cfg_ateccx08a_i2c_default;
    cfg.devtype = ATECC608A;
    cfg.iface.atcai2c.slave_address = 0xC0;
    cfg.iface.atcai2c.bus = 0;
    cfg.iface.atcai2c.baud = 400000;
    cfg.wake_delay = 3000;
    cfg.rx_retries = 20;

    ATCA_STATUS status;
    uint8_t serial_number[9];

    status = atcab_init(&cfg);
    if (status != ATCA_SUCCESS) {
        Serial.printf("Init failed: %d\n", status);
        return;
    }

    status = atcab_read_serial_number(serial_number);
    if (status != ATCA_SUCCESS) {
        Serial.printf("Read SN failed: %d\n", status);
        atcab_release();
        return;
    }

    Serial.print("Serial Number: ");
    for (int i = 0; i < 9; i++) Serial.printf("%02X", serial_number[i]);
    Serial.println();

    bool cfg_locked = true, data_locked = true;
    if (atcab_is_locked(LOCK_ZONE_CONFIG, &cfg_locked) == ATCA_SUCCESS &&
        atcab_is_locked(LOCK_ZONE_DATA, &data_locked) == ATCA_SUCCESS) {
        Serial.printf("Config zone: %s\n", cfg_locked ? "LOCKED" : "unlocked");
        Serial.printf("Data zone:  %s\n", data_locked ? "LOCKED" : "unlocked");
    }

#if PROVISION_CONFIG_AND_LOCK
    if (cfg_locked) {
        Serial.println("Config already LOCKED. Skip provision. Only writing keys.");
    } else {
        // ----- ขั้นตอนที่ 1 & 2: ตั้ง SlotConfig แล้วเขียน Config Zone -----
        uint8_t config_buf[ATCA_ECC_CONFIG_SIZE];
        if (atcab_read_config_zone(config_buf) != ATCA_SUCCESS) {
            Serial.println("Read config zone failed");
            atcab_release();
            return;
        }

        // Slot 10 = Data slot (เขียน/อ่าน Clear Text ได้): 0x83 0x20
        config_buf[SLOTCONFIG(SLOT_DATA) + 0] = 0x83;
        config_buf[SLOTCONFIG(SLOT_DATA) + 1] = 0x20;

        // Slot 11 = Data slot (เขียน/อ่าน Clear Text ได้): 0x83 0x20
        config_buf[SLOTCONFIG(SLOT_ID_11) + 0] = 0x83;
        config_buf[SLOTCONFIG(SLOT_ID_11) + 1] = 0x20;

        Serial.println("Writing Config Zone (SlotConfig for slot 10 & 11)...");
        status = atcab_write_config_zone(config_buf);
        if (status != ATCA_SUCCESS) {
            Serial.printf("Write config zone failed: %d\n", status);
            atcab_release();
            return;
        }
        Serial.println("Config Zone written OK.");

        // ----- ขั้นตอนที่ 3: Lock Config Zone (ทำแล้วแก้ไม่ได้ตลอดกาล) -----
        Serial.println("Locking Config Zone...");
        status = atcab_lock_config_zone();
        if (status != ATCA_SUCCESS) {
            Serial.printf("Lock config zone failed: %d\n", status);
            atcab_release();
            return;
        }
        Serial.println("Config zone LOCKED. You can now write keys.");
    }
#endif

    // ----- ขั้นตอนที่ 4: เขียน Key ลง slot -----
    // หมายเหตุ: ตาม CryptoAuthLib ต้อง Lock Data zone ก่อนถึงจะอ่าน slot กลับมาได้

    // (4a) เขียนแบบ data ที่ slot 10
    status = atcab_write_bytes_zone(ATCA_ZONE_DATA, SLOT_DATA, 0, KEY_32, 32);
    if (status == ATCA_SUCCESS) {
        Serial.println("Write key (data) slot 10 OK");
    } else {
        Serial.printf("Write key (data) slot 10 failed: %d\n", status);
    }

    // (4a2) เขียน "TH-GISTDA-DRONE3" (16 bytes) ลง slot 11
    status = atcab_write_bytes_zone(ATCA_ZONE_DATA, SLOT_ID_11, 0, DRONE_ID_SLOT11, 16);
    if (status == ATCA_SUCCESS) {
        Serial.println("Write slot 11 (TH-GISTDA-DRONE3) OK");
    } else {
        Serial.printf("Write slot 11 failed: %d (check SlotConfig for slot 11)\n", status);
    }

    // Lock Data zone ก่อน (ต้อง lock ก่อนถึงจะอ่าน slot ได้)
    if (!data_locked) {
        Serial.println("Locking Data zone...");
        status = atcab_lock_data_zone();
        if (status == ATCA_SUCCESS) {
            Serial.println("Data zone LOCKED.");
            data_locked = true;
        } else {
            Serial.printf("Lock data zone failed: %d\n", status);
        }
    }

    // อ่านกลับ slot 10 และ slot 11 (หลัง Data zone ถูก lock แล้ว)
    {
        uint8_t read_back[32];
        if (atcab_read_bytes_zone(ATCA_ZONE_DATA, SLOT_DATA, 0, read_back, 32) == ATCA_SUCCESS) {
            Serial.print("Read back slot 10: ");
            for (int i = 0; i < 32; i++) Serial.printf("%02X", read_back[i]);
            Serial.println(memcmp(KEY_32, read_back, 32) == 0 ? " Match" : " Mismatch");
        } else {
            Serial.println("Read back slot 10 failed (is Data zone locked?)");
        }
    }
    {
        uint8_t read_slot11[16];
        if (atcab_read_bytes_zone(ATCA_ZONE_DATA, SLOT_ID_11, 0, read_slot11, 16) == ATCA_SUCCESS) {
            Serial.print("Read back slot 11 (hex): ");
            for (int i = 0; i < 16; i++) Serial.printf("%02X ", read_slot11[i]);
            Serial.println();
            Serial.print("Read back slot 11 (ASCII): ");
            for (int i = 0; i < 16; i++) Serial.write(read_slot11[i]);
            Serial.println();
            Serial.println(memcmp(DRONE_ID_SLOT11, read_slot11, 16) == 0 ? "Slot 11: Match" : "Slot 11: Mismatch");
        } else {
            Serial.println("Read back slot 11 failed (is Data zone locked?)");
        }
    }

    // ----- HMAC: ใช้ key ใน slot 10 กับข้อความ "hello world" -----
    static const char HMAC_MSG[] = "hello world";
    const size_t hmac_msg_len = sizeof(HMAC_MSG) - 1;  // ไม่รวม '\0'
    uint8_t hmac_digest[32];

    Serial.println("--- HMAC (key from slot 10, message: \"hello world\") ---");
    status = atcab_sha_hmac(
        (const uint8_t*)HMAC_MSG,
        hmac_msg_len,
        SLOT_DATA,
        hmac_digest,
        SHA_MODE_TARGET_OUT_ONLY
    );
    if (status == ATCA_SUCCESS) {
        Serial.print("HMAC-SHA256: ");
        for (int i = 0; i < 32; i++) Serial.printf("%02X", hmac_digest[i]);
        Serial.println();
    } else {
        Serial.printf("HMAC failed: %d (slot 10 must allow HMAC use)\n", status);
    }

    atcab_release();
}

void loop() {
    delay(10000);
}
