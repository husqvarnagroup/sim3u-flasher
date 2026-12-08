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
            "  --delay N    extra dummy register reads per clock half-period "
            "(default 0)\n"
            "  -e           erase only, do not write\n"
            "  -v           verify only, do not write\n"
            "  -n           skip verify after write\n"
            "  -k           keep CPU halted after done\n"
            "  -d           debug: dump IDCODE and exit\n",
            prog);
}

static int parse_delay(const char *s, int *delay)
{
    char *end = NULL;
    long v = strtol(s, &end, 10);
    if (*s == '\0' || *end != '\0' || v < 0 || v > 1000) {
        fprintf(stderr, "[!] Bad delay '%s'\n", s);
        return -1;
    }
    *delay = (int)v;
    return 0;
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

struct options {
    int erase_only;
    int verify_only;
    int no_verify;
    int keep_halted;
    int debug;
    const char *soc;
    const char *swclk;
    const char *swdio;
    int delay;
};

static int parse_args(int argc, char **argv, struct options *o)
{
    static const struct option longopts[] = {
        {"soc", required_argument, NULL, 's'},
        {"swclk", required_argument, NULL, 'c'},
        {"swdio", required_argument, NULL, 'i'},
        {"delay", required_argument, NULL, 'w'},
        {NULL, 0, NULL, 0},
    };

    int c = 0;
    while ((c = getopt_long(argc, argv, "evnkd", longopts, NULL)) != -1) {
        switch (c) {
        case 's':
            o->soc = optarg;
            break;
        case 'c':
            o->swclk = optarg;
            break;
        case 'i':
            o->swdio = optarg;
            break;
        case 'w':
            if (parse_delay(optarg, &o->delay) != 0) {
                return -1;
            }
            break;
        case 'e':
            o->erase_only = 1;
            break;
        case 'v':
            o->verify_only = 1;
            break;
        case 'n':
            o->no_verify = 1;
            break;
        case 'k':
            o->keep_halted = 1;
            break;
        case 'd':
            o->debug = 1;
            break;
        default:
            usage(argv[0]);
            return -1;
        }
    }

    if (!o->soc || !o->swclk || !o->swdio) {
        usage(argv[0]);
        return -1;
    }

    if (o->erase_only && o->verify_only) {
        fprintf(stderr, "[!] -e and -v are mutually exclusive\n");
        return -1;
    }

    /* -d needs no firmware. Anything that touches flash does. */
    if (optind >= argc && !o->debug) {
        usage(argv[0]);
        return -1;
    }
    return 0;
}

static int flash(swd_ctx_t *ctx, const struct options *o, const uint8_t *fw,
                 uint32_t size)
{
    if (o->verify_only) {
        return sim3u_verify(ctx, fw, size);
    }
    if (sim3u_erase(ctx, size) != 0) {
        return -1;
    }
    if (o->erase_only) {
        return 0;
    }
    if (sim3u_write(ctx, fw, size) != 0) {
        return -1;
    }
    if (o->no_verify) {
        return 0;
    }
    return sim3u_verify(ctx, fw, size);
}

int main(int argc, char **argv)
{
    struct options o = {0};
    if (parse_args(argc, argv, &o) != 0) {
        return 1;
    }

    uint8_t *fw = NULL;
    uint32_t size = 0;

    if (optind < argc && !o.debug) {
        fw = load_file(argv[optind], &size);
        if (!fw) {
            return 1;
        }
        printf("[+] Loaded %u bytes from %s\n", size, argv[optind]);
    }

    swd_ctx_t *ctx = swd_open(o.soc, o.swclk, o.swdio, o.delay);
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

    if (o.debug) { /* Only the IDCODE was requested */
        ret = 0;
        goto out;
    }

    if (sim3u_check_device(ctx) != 0) {
        goto out;
    }

    printf("[*] Halting CPU...\n");
    if (swd_halt(ctx) != 0) {
        fprintf(stderr, "[!] CPU halt failed\n");
        goto out;
    }
    printf("[+] CPU halted.\n");

    /* A failed init leaves the flash as it was, so the CPU may run on */
    int changed = 0;
    ret = sim3u_init(ctx);
    if (ret != 0) {
        fprintf(stderr, "[!] Device init failed\n");
    } else {
        changed = !o.verify_only;
        ret = flash(ctx, &o, fw, size);
    }

    /* A partly erased or written image must not run */
    if (ret != 0 && changed) {
        fprintf(stderr, "[!] Keeping CPU halted\n");
        goto out;
    }

    if (!o.keep_halted && !changed) {
        printf("[*] Resuming CPU...\n");
        if (swd_run(ctx) != 0) {
            fprintf(stderr, "[!] CPU resume failed\n");
            ret = -1;
        } else {
            printf("[+] CPU running.\n");
        }
    }

    /* The old program counter is meaningless in the new image */
    if (!o.keep_halted && changed) {
        printf("[*] Resetting CPU...\n");
        if (swd_reset(ctx) != 0) {
            fprintf(stderr, "[!] CPU reset failed\n");
            ret = -1;
        } else {
            printf("[+] CPU reset.\n");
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
