// Copyright 2026 The KOBrowser Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// qemu plugin (needs a dynamically linked qemu-arm): counts the ARM
// instructions a program runs, and the bytes it loads from and stores to a
// watched range. The program names the range by calling
// syscall(0xf000, address, size). E-reader kernels map the framebuffer uncached,
// so loads from it cost far more than their instruction count says.
#include <inttypes.h>
#include <stdio.h>
#include <qemu-plugin.h>

QEMU_PLUGIN_EXPORT int qemu_plugin_version = QEMU_PLUGIN_VERSION;

static uint64_t instructions, loaded, stored, low, high;

static void on_access(unsigned cpu, qemu_plugin_meminfo_t info, uint64_t address, void* unused) {
    (void)cpu; (void)unused;
    if (address < low || address >= high) return;
    *(qemu_plugin_mem_is_store(info) ? &stored : &loaded) += 1u << qemu_plugin_mem_size_shift(info);
}

static void on_instructions(unsigned cpu, void* count) {
    (void)cpu;
    instructions += (uintptr_t)count;
}

static void on_translate(qemu_plugin_id_t id, struct qemu_plugin_tb* tb) {
    (void)id;
    size_t n = qemu_plugin_tb_n_insns(tb);
    qemu_plugin_register_vcpu_tb_exec_cb(tb, on_instructions, QEMU_PLUGIN_CB_NO_REGS, (void*)n);
    for (size_t i = 0; i < n; i++) {
        qemu_plugin_register_vcpu_mem_cb(qemu_plugin_tb_get_insn(tb, i), on_access,
                                         QEMU_PLUGIN_CB_NO_REGS, QEMU_PLUGIN_MEM_RW, NULL);
    }
}

static void on_syscall(qemu_plugin_id_t id, unsigned cpu, int64_t number, uint64_t a, uint64_t b,
                       uint64_t c, uint64_t d, uint64_t e, uint64_t f, uint64_t g, uint64_t h) {
    (void)id; (void)cpu; (void)c; (void)d; (void)e; (void)f; (void)g; (void)h;
    if (number == 0xf000) {
        low = a;
        high = a + b;
    }
}

static void on_finish(qemu_plugin_id_t id, void* unused) {
    (void)id; (void)unused;
    char text[128];
    snprintf(text, sizeof text, "insn %" PRIu64 " loaded %" PRIu64 " stored %" PRIu64 "\n",
             instructions, loaded, stored);
    qemu_plugin_outs(text);
}

QEMU_PLUGIN_EXPORT int qemu_plugin_install(qemu_plugin_id_t id, const qemu_info_t* info, int argc, char** argv) {
    (void)info; (void)argc; (void)argv;
    qemu_plugin_register_vcpu_tb_trans_cb(id, on_translate);
    qemu_plugin_register_vcpu_syscall_cb(id, on_syscall);
    qemu_plugin_register_atexit_cb(id, on_finish, NULL);
    return 0;
}
