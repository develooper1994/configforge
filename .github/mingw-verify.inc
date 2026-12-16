
#include <windows.h>
extern size_t cf_bench_watermark(void (*call)(void *), void *arg);

/* Only this diagnostic executable: a dedicated Windows thread commits
   256 KiB. The probe paints a 32 KiB window below its call boundary. */
__asm__(
".intel_syntax noprefix\n"
".globl cf_bench_watermark\n"
".seh_proc cf_bench_watermark\n"
"cf_bench_watermark:\n"
"push rbx\n.seh_pushreg rbx\n"
"push rdi\n.seh_pushreg rdi\n"
"push r12\n.seh_pushreg r12\n"
"push r13\n.seh_pushreg r13\n"
"push r14\n.seh_pushreg r14\n"
"sub rsp,32\n.seh_stackalloc 32\n.seh_endprologue\n"
"mov rbx,rcx\nmov r12,rdx\nmov r13,rsp\n"
"lea rdi,[r13-32768]\nmov ecx,4096\n"
"mov rax,0x5ab35f71a62cd984\ncld\nrep stosq\n"
"mov rcx,r12\ncall rbx\n"
"lea rdi,[r13-32768]\nmov ecx,4096\n"
"mov rax,0x5ab35f71a62cd984\ncld\nrepe scasq\n"
"je .Lcfbench_zero\nlea rax,[r13+8]\nsub rax,rdi\njmp .Lcfbench_done\n"
".Lcfbench_zero:\nxor eax,eax\n"
".Lcfbench_done:\nadd rsp,32\npop r14\npop r13\npop r12\npop rdi\npop rbx\nret\n"
".seh_endproc\n.att_syntax prefix\n"
);

static union {
    double align_double;
    void *align_pointer;
    unsigned char bytes[65536];
} bench_storage;
static volatile unsigned char bench_keep;

static cf_arena *bench_arena(void) {
    cf_arena *ar = cf_arena_fixed(bench_storage.bytes, sizeof bench_storage.bytes);
    if (ar == NULL) {
        abort();
    }
    return ar;
}

static void bench_empty(void *arg) {
    (void)arg;
}

static void bench_calibrate(void *arg) {
    volatile unsigned char bytes[4096];
    (void)arg;
    bytes[0] = 9;
    bytes[4095] = 8;
    bench_keep = (unsigned char)(bytes[0] + bytes[4095]);
}

static void bench_roundtrip_call(void *arg) {
    test_ini_roundtrip((cf_arena *)arg);
}

static DWORD WINAPI bench_stack_thread(LPVOID unused) {
    size_t empty;
    size_t calibration;
    size_t min_used = 32768u;
    size_t max_used = 0u;
    unsigned i;
    (void)unused;
    empty = cf_bench_watermark(bench_empty, NULL);
    calibration = cf_bench_watermark(bench_calibrate, NULL);
    for (i = 0; i < 31u; ++i) {
        size_t used = cf_bench_watermark(bench_roundtrip_call, bench_arena());
        if (used < min_used) min_used = used;
        if (used > max_used) max_used = used;
    }
    printf("STACK,%lu,%lu,%lu,%lu\n", (unsigned long)empty,
           (unsigned long)calibration, (unsigned long)min_used, (unsigned long)max_used);
    return empty > 64u || calibration < 4096u || min_used < 1024u ||
           max_used >= 32768u || g_fail != 0 ? 1u : 0u;
}

static int bench_windows(void) {
    LARGE_INTEGER freq, t0, t1;
    unsigned i;
    if (getenv("CF_VERIFY_STACK") != NULL) {
        HANDLE th = CreateThread(NULL, 262144u, bench_stack_thread, NULL, 0, NULL);
        DWORD result = 1;
        if (th == NULL) return 1;
        if (WaitForSingleObject(th, 10000u) == WAIT_OBJECT_0) {
            (void)GetExitCodeThread(th, &result);
        }
        (void)CloseHandle(th);
        return result == 0u ? 0 : 1;
    }
    for (i = 0; i < 2048u; ++i) test_ini_roundtrip(bench_arena());
    if (!QueryPerformanceFrequency(&freq) || !QueryPerformanceCounter(&t0)) return 1;
    for (i = 0; i < 32768u; ++i) test_ini_roundtrip(bench_arena());
    if (!QueryPerformanceCounter(&t1)) return 1;
    printf("TIME,%.9f,%lu,%lu\n",
           (double)(t1.QuadPart - t0.QuadPart) * 1e9 / (double)freq.QuadPart / 32768.0,
           (unsigned long)g_run, (unsigned long)g_fail);
    return g_fail != 0 ? 1 : 0;
}
