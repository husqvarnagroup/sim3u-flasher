/*
 * SPDX-FileCopyrightText: GARDENA GmbH
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "sim3u_flash.h"
#include "swd.h"

#include <stdio.h>
#include <string.h>

static int flash_busy_wait(swd_ctx_t *ctx)
{
    for (int i = 0; i < SIM3U_FLASH_BUSY_TIMEOUT; i++) {
        uint32_t cfg = 0;
        if (swd_mem_read32(ctx, SIM3U_FLASH_CONFIG_ALL, &cfg) != 0) {
            return -1;
        }
        if (!(cfg & SIM3U_FLASH_CONFIG_BUSYF)) {
            return 0;
        }
    }
    fprintf(stderr, "[!] Flash busy timeout\n");
    return -1;
}

/* Arm the controller for one erase or write (SIM3U_FLASH_KEY_SINGLE) or for a
   stream of writes (SIM3U_FLASH_KEY_MULTIPLE) */
static int flash_unlock(swd_ctx_t *ctx, uint32_t mode)
{
    if (swd_mem_write32(ctx, SIM3U_FLASH_KEY, SIM3U_FLASH_KEY_INITIAL) != 0) {
        return -1;
    }
    return swd_mem_write32(ctx, SIM3U_FLASH_KEY, mode);
}

int sim3u_check_device(swd_ctx_t *ctx)
{
    uint32_t id1 = 0;
    uint32_t id2 = 0;
    if (swd_mem_read32(ctx, SIM3U_DEVICEID2, &id2) != 0) {
        return -1;
    }
    if (swd_mem_read32(ctx, SIM3U_DEVICEID1, &id1) != 0) {
        return -1;
    }
    if (id2 != SIM3U_DEVICEID2_M3 || id1 != SIM3U_DEVICEID1_SIM3U167) {
        fprintf(stderr, "[!] Unexpected device ID 0x%08x 0x%08x\n", id2, id1);
        return -1;
    }
    printf("[+] Device: SiM3U167\n");
    return 0;
}

int sim3u_init(swd_ctx_t *ctx)
{
    /* Disable watchdog */
    if (swd_mem_write32(ctx, SIM3U_WDTIMER0_WDTKEY, SIM3U_WDTIMER0_KEY1) != 0) {
        return -1;
    }
    if (swd_mem_write32(ctx, SIM3U_WDTIMER0_WDTKEY, SIM3U_WDTIMER0_KEY2) != 0) {
        return -1;
    }
    if (swd_mem_write32(ctx, SIM3U_WDTIMER0_CONTROL_SET,
                        SIM3U_WDTIMER0_DBGMD) != 0) {
        return -1;
    }

    /* Enable flash controller clock */
    if (swd_mem_write32(ctx, SIM3U_CLKCTRL0_APBCLKG0_SET,
                        SIM3U_CLKCTRL0_FLCTRLCEN) != 0) {
        return -1;
    }

    /* Ensure erase mode is cleared */
    if (swd_mem_write32(ctx, SIM3U_FLASH_CONFIG_CLR,
                        SIM3U_FLASH_CONFIG_ERASEEN) != 0) {
        return -1;
    }

    return 0;
}

static int erase_page(swd_ctx_t *ctx, uint32_t addr)
{
    int ret = -1;

    if (flash_busy_wait(ctx) != 0) {
        return -1;
    }

    if (swd_mem_write32(ctx, SIM3U_FLASH_CONFIG_SET,
                        SIM3U_FLASH_CONFIG_ERASEEN) != 0) {
        goto out;
    }
    if (swd_mem_write32(ctx, SIM3U_FLASH_WRADDR, addr) != 0) {
        goto out;
    }
    if (flash_unlock(ctx, SIM3U_FLASH_KEY_SINGLE) != 0) {
        goto out;
    }
    /* Writing any value to WRDATA triggers the erase */
    if (swd_mem_write32(ctx, SIM3U_FLASH_WRDATA, 0x00000000u) != 0) {
        goto out;
    }
    if (flash_busy_wait(ctx) != 0) {
        goto out;
    }

    ret = 0;

out:
    /* On failure the key may still be armed from KEY_INITIAL/KEY_SINGLE;
       re-lock so a stray WRDATA write cannot trigger an erase */
    if (ret != 0) {
        swd_mem_write32(ctx, SIM3U_FLASH_KEY, SIM3U_FLASH_KEY_LOCK);
    }
    /* With ERASEEN still set, programming would erase pages instead */
    if (swd_mem_write32(ctx, SIM3U_FLASH_CONFIG_CLR,
                        SIM3U_FLASH_CONFIG_ERASEEN) != 0) {
        ret = -1;
    }
    return ret;
}

int sim3u_erase(swd_ctx_t *ctx, uint32_t size)
{
    uint32_t num_pages =
        (size + SIM3U_FLASH_PAGE_SIZE - 1) / SIM3U_FLASH_PAGE_SIZE;
    printf("[*] Erasing %u page(s)...\n", num_pages);

    for (uint32_t page = 0; page < num_pages; page++) {
        uint32_t addr = SIM3U_FLASH_BASE + page * SIM3U_FLASH_PAGE_SIZE;
        if (erase_page(ctx, addr) != 0) {
            fprintf(stderr, "[!] Erase failed at page %u (0x%08x)\n", page,
                    addr);
            return -1;
        }
        if ((page & 0xF) == 0 || page == num_pages - 1) {
            printf("  erased %u / %u\r", page + 1, num_pages);
            fflush(stdout);
        }
    }

    printf("\n[+] Erase complete.\n");
    return 0;
}

int sim3u_write(swd_ctx_t *ctx, const uint8_t *data, uint32_t size)
{
    uint32_t hw_count = (size + 1) / 2;
    printf("[*] Writing %u bytes (%u halfwords)...\n", size, hw_count);

    if (flash_busy_wait(ctx) != 0) {
        return -1;
    }

    if (flash_unlock(ctx, SIM3U_FLASH_KEY_MULTIPLE) != 0) {
        return -1;
    }

    /* WRADDR is written once: in multiple-write mode the controller
       auto-increments it after every WRDATA write. */
    int ret = swd_mem_write32(ctx, SIM3U_FLASH_WRADDR, SIM3U_FLASH_BASE);

    enum { WRITE_CHUNK_HW = 256 };
    uint32_t chunk[WRITE_CHUNK_HW] = {0};

    for (uint32_t i = 0; ret == 0 && i < hw_count; i += WRITE_CHUNK_HW) {
        uint32_t n = hw_count - i;
        if (n > WRITE_CHUNK_HW) {
            n = WRITE_CHUNK_HW;
        }

        for (uint32_t j = 0; j < n; j++) {
            uint32_t k = i + j;
            chunk[j] = (2 * k + 1 < size) ? (uint32_t)data[2 * k] |
                                                ((uint32_t)data[2 * k + 1] << 8)
                                          : (uint32_t)data[2 * k] | 0xFF00u;
        }

        if (swd_mem_write_fixed(ctx, SIM3U_FLASH_WRDATA, chunk, n) != 0) {
            ret = -1;
            break;
        }

        printf("  written %u / %u bytes\r", (i + n) * 2, size);
        fflush(stdout);
    }

    if (ret == 0) {
        ret = flash_busy_wait(ctx);
    }

    /* Always lock. A failed lock write leaves flash writable, so report it. */
    int lock_ret = swd_mem_write32(ctx, SIM3U_FLASH_KEY, SIM3U_FLASH_KEY_LOCK);
    if (ret == 0 && lock_ret != 0) {
        fprintf(stderr, "[!] Flash re-lock failed\n");
        ret = -1;
    }

    if (ret != 0) {
        fprintf(stderr, "[!] Write failed\n");
        return -1;
    }

    printf("\n[+] Write complete.\n");
    return 0;
}

int sim3u_verify(swd_ctx_t *ctx, const uint8_t *data, uint32_t size)
{
    enum { VERIFY_CHUNK_WORDS = 256 }; /* 1 KB per block read */
    uint32_t words[VERIFY_CHUNK_WORDS] = {0};

    printf("[*] Verifying %u bytes...\n", size);

    for (uint32_t off = 0; off < size; off += sizeof(words)) {
        uint32_t bytes = size - off;
        if (bytes > sizeof(words)) {
            bytes = sizeof(words);
        }
        uint32_t count = (bytes + 3) / 4;

        if (swd_mem_read_block(ctx, SIM3U_FLASH_BASE + off, words, count) !=
            0) {
            return -1;
        }

        for (uint32_t w = 0; w < count; w++) {
            uint32_t i = off + w * 4;
            /* Bytes past the end of the image always match */
            uint32_t expected = words[w];
            uint32_t n = (size - i >= 4) ? 4 : (size - i);
            memcpy(&expected, data + i, n);

            if (words[w] != expected) {
                fprintf(stderr,
                        "[!] Verify mismatch at 0x%08x: got 0x%08x expected "
                        "0x%08x\n",
                        SIM3U_FLASH_BASE + i, words[w], expected);
                return -1;
            }
        }
    }

    printf("[+] Verification passed.\n");
    return 0;
}
