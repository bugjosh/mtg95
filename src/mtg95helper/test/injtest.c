/* test: start a program suspended, add mtg95.dll to its imports in memory (the same code as
   mtg95.c), run it and report. Usage: injtest DLLPATH "COMMAND LINE" */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
static HMODULE g_self;
#define GetModuleFileNameA(m, b, n) (lstrcpynA(b, g_dllpath, n), (DWORD)strlen(b))
static char g_dllpath[MAX_PATH];
typedef LONG (NTAPI *NtQIP_t)(HANDLE, int, PVOID, ULONG, PULONG);
typedef struct { PVOID r1, peb, r2[2]; ULONG_PTR pid; PVOID r3; } PBI;

static int add_import_to_child(HANDLE proc)
{
    NtQIP_t q = (NtQIP_t)GetProcAddress(GetModuleHandleA("ntdll.dll"), "NtQueryInformationProcess");
    PBI pbi; DWORD base = 0, n = 0, prot, i, k, size, off_ilt, off_iat, off_hn, off_name, addr;
    IMAGE_DOS_HEADER dos; IMAGE_NT_HEADERS32 nt; IMAGE_IMPORT_DESCRIPTOR d, *descs;
    BYTE *blk, *mem = NULL; SIZE_T got; char dll[MAX_PATH]; size_t dl;
    if (!q || q(proc, 0, &pbi, sizeof pbi, NULL) < 0) return 0;
    if (!ReadProcessMemory(proc, (BYTE *)pbi.peb + 8, &base, 4, &got) || !base) return 0;
    if (!ReadProcessMemory(proc, (void *)(ULONG_PTR)base, &dos, sizeof dos, &got) || dos.e_magic != IMAGE_DOS_SIGNATURE ||
        !ReadProcessMemory(proc, (BYTE *)(ULONG_PTR)base + dos.e_lfanew, &nt, sizeof nt, &got) ||
        nt.Signature != IMAGE_NT_SIGNATURE || nt.OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR32_MAGIC)
        return 0;
    for (;; n++) {                                   /* the program's own descriptors */
        if (n > 256 || !ReadProcessMemory(proc, (BYTE *)(ULONG_PTR)base +
                nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress + n * sizeof d, &d, sizeof d, &got))
            return 0;
        if (!d.Name && !d.FirstThunk) break;
    }
    dl = GetModuleFileNameA(g_self, dll, MAX_PATH);
    if (!dl || dl >= MAX_PATH) return 0;
    off_ilt = (n + 2) * sizeof d; off_iat = off_ilt + 8; off_hn = off_iat + 8;
    off_name = off_hn + 16; size = off_name + (DWORD)dl + 1;
    {   /* the loader ignores an import table outside the image: use the unused end of a writable
           section, or else memory after the image with SizeOfImage extended over it */
        IMAGE_SECTION_HEADER sh[96];
        WORD ns = nt.FileHeader.NumberOfSections, j;
        BYTE *at = (BYTE *)(ULONG_PTR)base + dos.e_lfanew + 4 + sizeof(IMAGE_FILE_HEADER) + nt.FileHeader.SizeOfOptionalHeader;
        if (ns > 96 || !ReadProcessMemory(proc, at, sh, ns * sizeof sh[0], &got)) ns = 0;
        DWORD imp = nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress, pass;
        /* first the section that holds the program's own import table, then sections with file data */
        for (pass = 0; pass < 3 && !mem; pass++)
        for (k = 0; k < ns && !mem; k++) {
            DWORD start = sh[k].VirtualAddress + max(sh[k].Misc.VirtualSize, sh[k].SizeOfRawData), end = nt.OptionalHeader.SizeOfImage;
            if (!(sh[k].Characteristics & IMAGE_SCN_MEM_WRITE) || (sh[k].Characteristics & IMAGE_SCN_MEM_EXECUTE)) continue;
            if (pass == 0 && !(imp >= sh[k].VirtualAddress && imp < start)) continue;
            if (pass == 1 && !sh[k].SizeOfRawData) continue;
            for (j = 0; j < ns; j++)
                if (sh[j].VirtualAddress > sh[k].VirtualAddress && sh[j].VirtualAddress < end) end = sh[j].VirtualAddress;
            start = (start + 15) & ~15u;
            if (end > start && end - start >= size) mem = (BYTE *)(ULONG_PTR)(base + start);
        }
        if (!mem) {
            for (addr = (base + nt.OptionalHeader.SizeOfImage + 0xFFFF) & ~0xFFFFu, i = 0; i < 4096 && !mem; i++, addr += 0x10000)
                mem = (BYTE *)VirtualAllocEx(proc, (void *)(ULONG_PTR)addr, size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
            if (!mem) return 0;
            nt.OptionalHeader.SizeOfImage = ((DWORD)((ULONG_PTR)mem - base) + size + 0xFFF) & ~0xFFFu;
        }
    }
    blk = (BYTE *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, size);
    if (!blk) return 0;
    descs = (IMAGE_IMPORT_DESCRIPTOR *)blk;
#define RVA(off) ((DWORD)((ULONG_PTR)mem + (off) - base))
    descs[0].OriginalFirstThunk = RVA(off_ilt);
    descs[0].Name = RVA(off_name);
    descs[0].FirstThunk = RVA(off_iat);
    ReadProcessMemory(proc, (BYTE *)(ULONG_PTR)base + nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress,
                      &descs[1], n * sizeof d, &got);
    *(DWORD *)(blk + off_ilt) = RVA(off_hn);
    *(DWORD *)(blk + off_iat) = RVA(off_hn);
    memcpy(blk + off_hn + 2, "mtg95_init", 11);
    memcpy(blk + off_name, dll, dl + 1);
    nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress = RVA(0);
    nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].Size = (n + 2) * sizeof d;
    nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_BOUND_IMPORT].VirtualAddress = 0;
    nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_BOUND_IMPORT].Size = 0;
    if (!nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IAT].VirtualAddress) {
        /* no IAT directory: without one the loader looks for the section holding the import table to
           make writable, and finds none for a table in a section's spare room. Give it the range of
           all the address tables. */
        DWORD lo = RVA(off_iat), hi = RVA(off_iat) + 8, v;
        for (k = 1; k <= n; k++) {
            DWORD t = descs[k].FirstThunk, cnt = 0;
            if (!t) continue;
            if (t < lo) lo = t;
            while (cnt < 8192 && ReadProcessMemory(proc, (BYTE *)(ULONG_PTR)base + t + cnt * 4, &v, 4, &got) && v) cnt++;
            if (t + (cnt + 1) * 4 > hi) hi = t + (cnt + 1) * 4;
        }
        nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IAT].VirtualAddress = lo;
        nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IAT].Size = hi - lo;
    }
#undef RVA
    i = WriteProcessMemory(proc, mem, blk, size, &got) &&
        VirtualProtectEx(proc, (BYTE *)(ULONG_PTR)base + dos.e_lfanew, sizeof nt, PAGE_READWRITE, &prot) &&
        WriteProcessMemory(proc, (BYTE *)(ULONG_PTR)base + dos.e_lfanew, &nt, sizeof nt, &got);
    if (i) VirtualProtectEx(proc, (BYTE *)(ULONG_PTR)base + dos.e_lfanew, sizeof nt, prot, &prot);
    HeapFree(GetProcessHeap(), 0, blk);
    return (int)i;
}

int main(int argc, char **argv)
{
    STARTUPINFOA si = { sizeof si }; PROCESS_INFORMATION pi; DWORD code = 0, w;
    if (argc < 3) return 2;
    lstrcpynA(g_dllpath, argv[1], MAX_PATH);
    if (!CreateProcessA(NULL, argv[2], NULL, NULL, FALSE, CREATE_SUSPENDED, NULL, NULL, &si, &pi)) { printf("CreateProcess %lu\n", GetLastError()); return 1; }
    printf("add_import_to_child: %d\n", add_import_to_child(pi.hProcess));
    {   /* read back what the child will see */
        NtQIP_t q = (NtQIP_t)GetProcAddress(GetModuleHandleA("ntdll.dll"), "NtQueryInformationProcess");
        PBI pbi; DWORD base = 0; IMAGE_DOS_HEADER dos; IMAGE_NT_HEADERS32 nt; SIZE_T got; IMAGE_IMPORT_DESCRIPTOR d; int k;
        q(pi.hProcess, 0, &pbi, sizeof pbi, NULL);
        ReadProcessMemory(pi.hProcess, (BYTE *)pbi.peb + 8, &base, 4, &got);
        ReadProcessMemory(pi.hProcess, (void *)(ULONG_PTR)base, &dos, sizeof dos, &got);
        ReadProcessMemory(pi.hProcess, (BYTE *)(ULONG_PTR)base + dos.e_lfanew, &nt, sizeof nt, &got);
        printf("peb %p base %08lx imports rva %08lx size %lu sizeofimage %08lx\n", pbi.peb, base,
               nt.OptionalHeader.DataDirectory[1].VirtualAddress, nt.OptionalHeader.DataDirectory[1].Size, nt.OptionalHeader.SizeOfImage);
        for (k = 0; k < 40; k++) {
            char nm[MAX_PATH] = "";
            ReadProcessMemory(pi.hProcess, (BYTE *)(ULONG_PTR)base + nt.OptionalHeader.DataDirectory[1].VirtualAddress + k * sizeof d, &d, sizeof d, &got);
            if (!d.Name && !d.FirstThunk) break;
            ReadProcessMemory(pi.hProcess, (BYTE *)(ULONG_PTR)base + d.Name, nm, sizeof nm - 1, &got);
            printf("  %2d %-40.40s ilt %08lx iat %08lx ts %08lx\n", k, nm, d.OriginalFirstThunk, d.FirstThunk, d.TimeDateStamp);
        }
    }
    ResumeThread(pi.hThread);
    w = WaitForSingleObject(pi.hProcess, argc > 3 ? (DWORD)atoi(argv[3]) : 4000);
    GetExitCodeProcess(pi.hProcess, &code);
    printf("after 4 s: %s, exit code %08lx\n", w == WAIT_TIMEOUT ? "still running" : "ended", code);
    if (w == WAIT_TIMEOUT) TerminateProcess(pi.hProcess, 0);
    return 0;
}
