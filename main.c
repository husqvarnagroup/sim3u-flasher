/*
 * SPDX-FileCopyrightText: GARDENA GmbH
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include <getopt.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include "swd.h"
#include "sim3u_flash.h"

static void usage(const char *prog)
{
    fprintf(stderr,
            "Usage: %s --soc NAME --swclk PIN --swdio PIN [options] "
            "<firmware.bin>\n"
            "  --soc NAME   host SoC: mt7688 or at91sam9x5\n"
            "  --swclk PIN  SWCLK pin, e.g. PC12 or 36\n"
            "  --swdio PIN  SWDIO pin, e.g. PC11 or 29\n"
            "  -e           erase only, do not write\n"
            "  -v           verify only, do not write\n"
            "  -n           skip verify after write\n"
            "  -k           keep CPU halted after done\n"
            "  -d           debug: dump IDCODE and exit\n"
            "\n"
            "Env:\n"
            "  SWD_DELAY=N   extra dummy register reads per clock half-period "
            "(default 0)\n",
            prog);
}

static uint8_t *load_file(const char *path, uint32_t *size_out)
{
    uint8_t *buf = NULL;
    long sz = 0;

    FILE *f = fopen(path, "rb");
    if (!f) {
        perror(path);
        return NULL;
    }
    if (fseek(f, 0, SEEK_END) != 0) {
        perror(path);
        goto out;
    }
    sz = ftell(f);
    if (fseek(f, 0, SEEK_SET) != 0) {
        perror(path);
        goto out;
    }
    if (sz <= 0 || sz > (long)SIM3U_FLASH_SIZE_256K) {
        fprintf(stderr, "[!] File size %ld out of range\n", sz);
        goto out;
    }
    buf = malloc((size_t)sz);
    if (!buf) {
        goto out;
    }
    if ((long)fread(buf, 1, (size_t)sz, f) != sz) {
        perror("fread");
        free(buf);
        buf = NULL;
        goto out;
    }
    *size_out = (uint32_t)sz;

out:
    fclose(f);
    return buf;
}

int main(int argc, char **argv)
{
    int opt_erase_only = 0;
    int opt_verify_only = 0;
    int opt_no_verify = 0;
    int opt_keep_halted = 0;
    int opt_debug = 0;
    const char *opt_soc = NULL;
    const char *opt_swclk = NULL;
    const char *opt_swdio = NULL;

    static const struct option longopts[] = {
        {"soc", required_argument, NULL, 's'},
        {"swclk", required_argument, NULL, 'c'},
        {"swdio", required_argument, NULL, 'i'},
        {NULL, 0, NULL, 0},
    };

    int c = 0;
    while ((c = getopt_long(argc, argv, "evnkd", longopts, NULL)) != -1) {
        switch (c) {
        case 's':
            opt_soc = optarg;
            break;
        case 'c':
            opt_swclk = optarg;
            break;
        case 'i':
            opt_swdio = optarg;
            break;
        case 'e':
            opt_erase_only = 1;
            break;
        case 'v':
            opt_verify_only = 1;
            break;
        case 'n':
            opt_no_verify = 1;
            break;
        case 'k':
            opt_keep_halted = 1;
            break;
        case 'd':
            opt_debug = 1;
            break;
        default:
            usage(argv[0]);
            return 1;
        }
    }

    if (!opt_soc || !opt_swclk || !opt_swdio) {
        usage(argv[0]);
        return 1;
    }

    if (opt_erase_only && opt_verify_only) {
        fprintf(stderr, "[!] -e and -v are mutually exclusive\n");
        return 1;
    }

    /* -d needs no firmware. Anything that touches flash does. */
    if (optind >= argc && !opt_debug) {
        usage(argv[0]);
        return 1;
    }

    uint8_t *fw = NULL;
    uint32_t size = 0;

    if (optind < argc && !opt_debug) {
        fw = load_file(argv[optind], &size);
        if (!fw) {
            return 1;
        }
        printf("[+] Loaded %u bytes from %s\n", size, argv[optind]);
    }

    swd_ctx_t *ctx = swd_open(opt_soc, opt_swclk, opt_swdio);
    if (!ctx) {
        free(fw);
        return 1;
    }
    printf("[+] Host: %s\n", swd_host(ctx));

    int ret = -1;

    uint32_t idcode = 0;
    if (swd_connect(ctx, &idcode) != 0) {
        fprintf(stderr, "[!] SWD connect failed\n");
        goto out;
    }
    printf("[+] IDCODE: 0x%08x\n", idcode);

    if (idcode != SIM3U_EXPECTED_IDCODE) {
        fprintf(stderr, "[!] Unexpected IDCODE (expected 0x%08x)\n",
                SIM3U_EXPECTED_IDCODE);
        goto out;
    }

    if (opt_debug) { /* Only the IDCODE was requested */
        ret = 0;
        goto out;
    }

    printf("[*] Halting CPU...\n");
    if (swd_halt(ctx) != 0) {
        fprintf(stderr, "[!] CPU halt failed\n");
        goto out;
    }
    printf("[+] CPU halted.\n");

    if (sim3u_init(ctx) != 0) {
        fprintf(stderr, "[!] Device init failed\n");
        goto out;
    }

    if (opt_verify_only) {
        ret = sim3u_verify(ctx, fw, size);
    } else {
        ret = sim3u_erase(ctx, size);
        if (ret == 0 && !opt_erase_only) {
            ret = sim3u_write(ctx, fw, size);
            if (ret == 0 && !opt_no_verify) {
                ret = sim3u_verify(ctx, fw, size);
            }
        }
    }

    if (!opt_keep_halted) {
        printf("[*] Resuming CPU...\n");
        if (swd_run(ctx) != 0) {
            fprintf(stderr, "[!] CPU resume failed\n");
        } else {
            printf("[+] CPU running.\n");
        }
    }

    if (ret == 0) {
        printf("[+] Done.\n");
    }

out:
    swd_close(ctx);
    free(fw);
    return ret ? 1 : 0;
}
