// SPDX-FileCopyrightText: Copyright 2026 bbport contributors
// SPDX-License-Identifier: GPL-2.0-or-later
#include <cstdlib>
#include <chrono>
#include <cstdint>
#include <cstddef>
#include <setjmp.h>
// Renderer tests have no guest process. Clock/host-thread services work; guest accesses abort.
extern "C" {
thread_local sigjmp_buf* runtime_fault_recover = nullptr;
uint32_t runtime_disabled_optimizations = 0;
uint64_t runtime_experiment_bits = 0;
uint64_t runtime_tsc_frequency() { return 1000000000; }
int runtime_file_translate(const char*, char*, size_t) { std::abort(); }
uint64_t runtime_memory_clamp(uintptr_t, uint64_t) { std::abort(); }
uint64_t runtime_process_time_us() { return std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
int runtime_memory_region(uintptr_t, uintptr_t*, uintptr_t*, int*) { std::abort(); }
int runtime_memory_is_mapped(uintptr_t, uint64_t) { std::abort(); }
void runtime_memory_set_gpu_hooks(void (*)(uintptr_t, uint64_t),
    void (*)(uintptr_t, uint64_t), void (*)(uintptr_t, uint64_t)) { std::abort(); }
void runtime_thread_attach_host(const char*) {}
void runtime_memory_gpu_protect(uintptr_t, uint64_t, int, int) { std::abort(); }
void runtime_restart() { std::abort(); }
uint64_t runtime_process_time_counter() { return runtime_process_time_us() * 1000; }
int32_t* runtime_errno() { std::abort(); }
int runtime_memory_write_backing(uintptr_t, const void*, uint64_t) { std::abort(); }
void runtime_memory_read_backing(uintptr_t, void*, uint64_t) { std::abort(); }
const uint64_t* runtime_memory_generation() { static const uint64_t generation = 0; return &generation; }
void runtime_memory_note_write(uintptr_t, uint64_t) { std::abort(); }
void runtime_memory_set_note_write_hook(void (*)(uintptr_t, uint64_t)) {}
void runtime_memory_set_cpu_write_hook(void (*)(uintptr_t, uint64_t)) {}
void runtime_memory_set_write_watch(uintptr_t, uint64_t, int) { std::abort(); }
void runtime_memory_set_guest_chunk_allocator(int (*)(uint64_t, uint64_t)) {}
void runtime_memory_set_guest_chunk_whole(int) {}
int runtime_memory_vma_info(uintptr_t, int*, int*, uintptr_t*) { std::abort(); }
void runtime_memory_trap(uintptr_t, uint64_t, unsigned, int) { std::abort(); }
unsigned runtime_memory_trap_reasons(uintptr_t) { std::abort(); }
int runtime_memory_direct_phys(uintptr_t, uint64_t*, uintptr_t*) { std::abort(); }
void* runtime_memory_backing_pointer(uint64_t) { std::abort(); }
uintptr_t runtime_memory_resolve(const char*) { std::abort(); }
void runtime_wait_report(double) {}
void runtime_sleep_stats(uint64_t* calls, uint64_t* ns) { *calls = 0; *ns = 0; }
uint64_t runtime_heap_growths() { return 0; }
}
// Input prompts and reverse-engineering watches (no pad, no game files here).
extern "C" {
int runtime_pad_prompt_device() { return 0; }
unsigned runtime_pad_prompt_generation() { return 0; }
int runtime_pad_mouse_look() { return 0; }
int runtime_pad_prompt(const char*, int, char*, int) { return 0; }
int runtime_pad_prompt_nintendo() { return 0; }
int runtime_pad_button(const char*) { return -1; }
int runtime_file_host_path(const char*, char*, size_t) { return -1; }
void runtime_re_watch(uint64_t) {}
}
// The guest memory, heap growth, files and saves services the renderer library gained since
// (none of them is reached without a guest).
extern "C" {
int runtime_extra_direct_map(uint64_t, uint64_t, void**) { return -1; }
const char* runtime_file_user_dir(void) { return "."; }
void* runtime_low_map(size_t, int) { return nullptr; }
int runtime_memory_commit(uint64_t, uint64_t) { std::abort(); }
void runtime_memory_commit_ahead(uint64_t, uint64_t) { std::abort(); }
int runtime_memory_decommit(uint64_t, uint64_t) { std::abort(); }
int runtime_memory_deferred(uint64_t*, uint64_t*) { return 0; }
void runtime_memory_discard_direct(uint64_t, uint64_t) { std::abort(); }
void runtime_memory_note_pinned(uint64_t, uint64_t) {}
int runtime_memory_pool_fd(void) { return -1; }
void runtime_memory_set_grow(const uint64_t*, uint64_t) {}
void runtime_memory_set_guest_chunk_free(void (*)(uint64_t, uint64_t)) {}
void runtime_memory_set_guest_chunk_private(int (*)(uint64_t, uint64_t, void*)) {}
void runtime_memory_set_guest_lazy(int) {}
void runtime_memory_set_host_only_allocations(uint64_t) {}
void runtime_memory_trap_stats(uint64_t* a, uint64_t* b, uint64_t* c, uint64_t* d) { *a = *b = *c = *d = 0; }
int runtime_savedata_active_slot(char*, size_t) { return -1; }
}
// Hunter's Atlas and the menu sounds (src/runtime_map.c, src/runtime_atlas_state.c,
// src/runtime_menu_sound.c): no map menu, no character in the world, no travel, no sounds. The
// structures are only passed on, so a plain pointer stands for each (C linkage: the names alone
// link).
extern "C" {
int runtime_map_menu_open(void) { return 0; }
int runtime_map_menu_state(void*) { return 0; }
int runtime_map_location(void*) { return 0; }
int runtime_map_player_in_world(uintptr_t) { return 0; }
int runtime_map_location_in(uintptr_t, void*) { return 0; }
uint32_t runtime_map_confirm_button(void) { return 0; }
int runtime_atlas_flag(uint32_t) { return 0; }
uintptr_t runtime_atlas_player_token(void) { return 0; }
int runtime_atlas_travel_request(const void*) { return 0; }
int runtime_atlas_travel_status(void) { return 0; }
int runtime_atlas_travel_supported(void) { return 0; }
void runtime_audio_menu_event(int) {}
void runtime_audio_menu_stats(void*) {}
}
