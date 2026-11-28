# ADR 0089 — Bimble on Windows: the core, its host and the native app on Direct3D 12, one zip

- Status: Accepted, 28 Nov 2026
- Decided by: Pierre on 28 Nov 2026: macOS first (done, ADR 0088), then Windows; unsigned to start, with signing
  addable later without rework; no Windows machine is known to be available to him, so GitHub's `windows-latest`
  runner is the only Windows. The choices below were delegated to Claude (ticket WINAPP), each with its alternatives
  and what was measured on the runner. What could not be verified without a real Windows machine and GPU is listed
  under "Not verified".
- Concerns: ADR 0084 (a native app beside the web lab), ADR 0088 (the macOS port, its model), ADR 0069 (release
  archives), tickets WIN1 and WIN2 (the first Windows rows), the audit of 26 Nov 2026 (section B, B5–B8).
- Reversal cost: low. Platform files (`host/platform_win.c`, `native/windows/`), build scripts and tests. Code shared
  with Linux and macOS is touched only under `_WIN32`, and the shader *format* per device.

## Context

Before this ticket `ccore-windows` failed to compile (`platform_win.c` lacked the LINKF, SIZE2 and SIZE3 hooks of
`cc_platform`; two tests called `mkdir(path, mode)`), the release's Windows row failed (`open prints` and an `EPERM`
when the test removed its folder), and the audit said "none of the Windows path code has run on Windows". The dev
machine is aarch64 Linux: the loop is `.github/workflows/winapp.yml` on `windows-latest` (x86_64), and llvm-mingw
cross-compiles the same code on the dev machine before each round.

## Decision

1. **One toolchain: MSYS2 CLANG64** (clang and lld for `x86_64-w64-mingw32`, the UCRT, libc++, winpthreads) for the
   core, the host, the native app and the release, as the existing rows. Alternatives: MSVC (`cl` or clang-cl) would
   need another set of flags, C11 atomics and threads through other headers, and a second build script for one
   platform. llvm-mingw (the same LLVM, mingw-w64 headers and UCRT) builds the same files on the Linux dev machine:
   every compile and link error of this ticket was found there first. Programs are linked `-static`: they import only
   Windows' own DLLs and the UCRT's `api-ms-win-crt-*` (release_test checks it).
2. **The platform layer** (`host/platform_win.c`), every `cc_platform` hook, UTF-8 paths through the wide API:
   - `mem_available`: `GlobalMemoryStatusEx` (available physical memory); `BIMBLE_MEM_AVAILABLE` overrides it as on
     POSIX.
   - `read_file`, `read_range`: `CreateFileW` with every share mode (a file another program writes is read; this
     process may replace or delete it meanwhile), `ReadFile` at `OVERLAPPED` offsets (no shared seek between threads),
     the size read first (a file too large is refused before a byte is read).
   - `cache_dir`: `BIMBLE_CACHE_DIR`, else `%LOCALAPPDATA%/bimble/Cache`. Link caches stay beside the IFC by default.
   - `spawn`: `CreateThread`, 8 MiB of stack reserved (the IFC reader recurses), detached.
   - `map_file`: `CreateFileMappingW` and `MapViewOfFile`, the file handle closed once the section exists. Windows
     refuses to replace or delete a file while a view of it is mapped, where POSIX keeps the old inode; the link cache
     rewrites a cache it has mapped (`link_cache.c` index_run). A replace tries the POSIX rename below first (one step:
     the name is never missing; with the two-step fallback a reader saw a cache gone for a moment); when it fails and this
     process maps the target, the target is renamed aside (`<path>.old-<pid>-<n>`; a mapped file may be renamed) and the
     last `unmap_file` of it deletes that name. `test/platform_test.c` checks this on every system and prints which way
     the replace went.
   - Replacing a file: `SetFileInformationByHandle(FileRenameInfoEx)` with POSIX semantics, which replaces a target
     another handle holds open with `FILE_SHARE_DELETE` (the session file's append handle); `MoveFileExW` as the
     fallback (older systems, FAT, network shares), retried 10 × 20 ms on a sharing error (a scanner).
   - Another program and a cache (a sync client, an antivirus, an editor). Bimble opens and maps a cache with every
     share mode, so others may read, rename or open it. Windows itself refuses another program a truncate, a rewrite
     in place or a delete of a file Bimble has mapped (`ERROR_USER_MAPPED_FILE`): that program gets the error, Bimble's
     view stays valid. When Bimble writes a cache (a temporary file, then the replace above) and another program holds
     the target open without `FILE_SHARE_DELETE`, the replace is tried again for 200 ms, then fails and the temporary
     file is removed: a new conversion then writes its cache into the cache folder instead (`link_cache.c`, as for a
     read-only folder; the row's note and the report say so, in the read-only folder's words); the indexing of an
     existing cache fails with "the completed cache cannot be written" (the job's message), and the link keeps the
     cache it was drawn from. A sharing error held by another program is not exercised by a test on Windows yet.
     A cache damaged while no link has it loaded (the host stopped, or the link unloaded) is found at the next load and
     converted again, on Windows as on Linux (`link_folder_test`, which on Windows unloads the link before damaging its
     cache: another process cannot truncate a mapped file there).
   - Long paths: near `MAX_PATH` a path gets the `\\?\` prefix (`cc_win_wpath`), so a 255-byte name in a deep folder
     works without the system's LongPathsEnabled policy. The path rule refuses a `\\?\` a user types before that.
   - `trim`: `HeapCompact` of the process heap (the UCRT's malloc); the working set is not trimmed.
3. **The host's clean stop.** Windows has no SIGTERM to send a process (Node's `kill()` is `TerminateProcess`). The
   console's events (Ctrl+C, Ctrl+Break, closing the console, logoff, shutdown) stop the host as SIGINT does: the
   session's last change is written. Tests stop it with `POST /quit`, which exists only when the host was started with
   `BIMBLE_TEST_QUIT=1`; the token, Host and Origin rules come first, and a user's host answers 404.
4. **`open` leaves its working folder** on Windows for the program's own (which cannot be deleted while it runs):
   a process's working folder cannot be removed there, and a GUI launch's can be anywhere. The paths kept for later
   (the model, `--session`, `--config-dir`, `BIMBLE_CACHE_DIR`) are made absolute first. The plain `serve` mode keeps
   its working folder (the tests and the dev loop use relative paths).
5. **The roots rule on Windows** (audit B5–B7) runs as real tests on the runner (`test/fs_test.mjs`): `\\?\` and
   `\\?\UNC\`, `\\server\share` and `//server/share`, DOS device names (`CON`, `NUL`, `COM1`, `lpt1.txt`, `AUX `,
   `CONOUT$`), alternate data streams (`b.ifc:zone`, `sub::$INDEX_ALLOCATION`), trailing dots and spaces, another case,
   backslashes, `X:rel`, a junction to outside the roots (listed as a link, never followed; listing it is outside) and a
   short 8.3 name (outside, or its long name inside the roots: never a way out). A symbolic link or a junction is never
   followed while listing on Windows. `POST /stage` makes a new folder in `%TEMP%` (never one already there).
6. **Shaders: DXIL committed beside the SPIR-V and the MSL.** SDL's Direct3D 12 backend takes DXIL (shader model 6.0)
   or DXBC. `native/build.sh shaders --dxil` makes `shaders/gen/<name>.dxil.h` from the *committed* SPIR-V by the steps
   SDL_shadercross's own DXIL path takes: SPIRV-Cross to HLSL (shader model 6.0, SDL's register spaces), then
   `dxc -E main -T vs_6_0 | ps_6_0 | cs_6_0`, signed by DXC's validator (`libdxil.so`; Direct3D 12 refuses an unsigned
   container). Line 1 is the source signature, line 2 the two tools' versions and the SPIR-V header's sha1, the rest a C
   array; `shaders --check` verifies all three formats. The tools are pinned: shadercross (as for MSL) and Microsoft's
   DXC 1.9.2609 for Linux x86_64 (`native/windows/dxc.sh`, sha256 checked). The DXIL is made on x86_64 Linux
   (winapp.yml's `dxil` job): Arch Linux ARM's aarch64 DXC package (1.10.2605) asserts on any shader (measured).
   Alternatives: DXBC through FXC (Windows only, shader model 5.1); compiling at build time on the Windows runner (a
   shader tool in every Windows build); SDL's Vulkan backend only (no driver on many machines, none on the runner).
7. **Which backend.** The device is created with both SPIR-V and DXIL; SDL tries Direct3D 12 before Vulkan, and the
   renderer takes the format the device lists (`render_int.h` `nv_shader_pick`). So Direct3D 12 is shipped, Vulkan is
   the fallback where only it works, and `SDL_GPU_DRIVER=vulkan` chooses it. Direct3D 12 is on every Windows 10 and 11
   machine, with WARP (the software adapter) where there is no GPU (a VM, a remote session); a Vulkan driver is not.
8. **The app's Windows pieces** (`native/windows/`):
   - a GUI program (no console window); `--version`, `--offscreen` and `--last-log` print to the console of the program
     that started it (`AttachConsole`), or to the pipes it was given;
   - the manifest: per-monitor DPI awareness v2, the process code page UTF-8 (so the C runtime's own file calls take
     the core's UTF-8 paths; Windows 10 1903 or newer), long paths, `asInvoker`, Common Controls 6;
   - `bimble.rc`: the icon (made from `packaging/icon-*.png`), the manifest, the version from `ccore/VERSION`;
   - offscreen is a hidden Win32 window never claimed (Direct3D 12 presents to an HWND, which SDL's offscreen driver
     has not), as on macOS;
   - places: settings `%APPDATA%/Bimble` (bimble-ccore's too), caches `%LOCALAPPDATA%/bimble/Cache`, session logs
     `%LOCALAPPDATA%/bimble/Logs/sessions` (the web lab's `.../Logs/web-sessions`);
   - the crash handler: `SetUnhandledExceptionFilter` and SIGABRT write a line and the stack (walked with the x64 unwind
     tables, `RtlVirtualUnwind`, no frame pointers needed) as `bimble(+0x<offset>)` lines into the session log; the
     log names the build id, the CodeView GUID and age of the `.pdb`. `native/build.sh app` keeps
     `out/app/debug/<id>/` (bimble.exe, bimble.pdb), the release attaches `bimble-<v>-x86_64-windows.pdb.zip`, and
     `native/symbolize.sh` runs `llvm-symbolizer` on it;
   - Open in the web lab starts `bimble-ccore.exe open <file>` beside `bimble.exe`, without a console window;
   - IME: SDL's default (text input only while a text field has focus).
9. **The zip** `bimble-ccore-<v>-x86_64-windows.zip` holds `bimble.exe` and `bimble-ccore.exe`, the lab, the licences
   and a README of ten lines with the first run of an unsigned program.
10. **Signing later, without rework.** `ccore/build.sh release` signs both programs through `SIGN_CMD` before zipping.
    The release job sets it from either an Authenticode certificate (`WINDOWS_CERT_PFX`, `WINDOWS_CERT_PASSWORD`) or
    Microsoft's Artifact Signing, formerly Trusted Signing (`AZURE_TENANT_ID`, `AZURE_CLIENT_ID`, `AZURE_CLIENT_SECRET`,
    `ARTIFACT_SIGNING_ENDPOINT`, `ARTIFACT_SIGNING_ACCOUNT`, `ARTIFACT_SIGNING_PROFILE`), with signtool, SHA-256 and an
    RFC 3161 timestamp. The steps are skipped while the secrets do not exist; they have never run.
11. **First run, unsigned.** Microsoft Defender SmartScreen shows "Windows protected your PC"; the user clicks
    **More info**, then **Run anyway**. Source: Microsoft Learn, "SmartScreen reputation for Windows app developers"
    (learn.microsoft.com/windows/apps/package-and-deploy/smartscreen-reputation, updated 17 Aug 2026): for a file
    with no signature, "Windows protected your PC"; "User must choose 'Run anyway' before the app can run. Enterprise
    policy can prevent continuation entirely." On Windows 11 with Smart App Control on, unsigned programs are blocked
    with no such button (same page). A signed but new program still shows a warning until its reputation builds; EV
    certificates no longer skip it (same page).

## Measured

On windows-latest, 28 Nov 2026 (winapp.yml; the journal `2026-11-28-winapp.md` has the rounds):

- The GPU: DXGI lists "Microsoft Basic Render Driver" (vendor 0x1414, WARP) as adapter 0; a Direct3D 12 device at
  feature level 11_0 is made on it, shader model 6.6, resource binding tier 3; a Vulkan loader is installed.
- The core and the host (winapp.yml's core job, from round 7 on): the compile check of every C file with `-Werror`, every
  C suite (1,292,700 checks, 0 failed), host_test and lab_boot (95/0), the 24 host suites that need no browser, and
  release_test 78/0.
- Direct3D 12 needed three portability fixes, each kept behind a device query and forced on Linux and Metal in the gate
  (`native_app_d3d`, `native_pick_d3d`, macapp.yml), so the Windows path runs on every platform:
  - a vertex output the fragment stage does not read moves `SV_Position` to another register, and Direct3D 12 links the
    stages by register: the fullscreen pass lost an unused varying;
  - Direct3D 12 cannot sample R32_UINT (no SHADER_SAMPLE for integer formats): the id buffer is a read-only storage
    texture there (two shader variants);
  - `SV_InstanceID` and `SV_VertexID` leave out an indirect draw's first instance and vertex offset (SDL documents
    both as not portable; SM 6.8's `SV_StartInstanceLocation` is not on WARP's 6.6): the instanced shaders read the
    copy from an instance-rate attribute (the Visible list bound as a vertex buffer too), the proxies their indices
    from an identity buffer (five shader variants).
- The app on WARP (orbit-zoom on the fixture, 1196 × 542): first picture 172 ms, moving frames 35.6 / 48.8 ms median /
  p95, input → app work done 0.4 / 0.4 / 7.2 ms, memory peak 122 MB, GPU 36 MB. WARP is a CPU rasteriser: these are
  not a measure of a Windows machine's speed. The fixture's picture differs from the Linux reference by 0.15 % of its
  pixels (limit 6 %); the truth test finds no element missing.
- On WARP: native_app_test 89/0, native_pick_test 32/0 (its quick-pick count is checked on hardware adapters only),
  release_test 78/0. native_geo found a bug of every platform: a link fitted alone 2,864 km from the scene origin was
  drawn in 171 mm f32 steps; a fit now moves the scene origin to its group when that group is more than 1 km away.
- Lavapipe (Mesa 26) crashes in its JIT on read-only storage images (NUI3's finding): the gate's forced id-buffer path
  says SKIP there; the product never takes that path on lavapipe (it can sample R32_UINT).
- Sizes (0.1.0-preview.8): `bimble.exe` 7.98 MB (static: SDL 3, FreeType, brotli, ImGui, the core, the boolean kernel,
  libc++); its `.pdb` 3.6 MB, zipped 0.53 MB; the zip with both programs and the lab 5.63 MB (1.87 MB without the app).
- The crash handler on the runner: a fault on purpose (`BIMBLE_TEST_CRASH`) is caught, the stack written to the session
  log, and `native/symbolize.sh` names `run_step (drive.c:571) ← drive_step (drive.c:583) ← main (app.c:1125)` from the
  build's `.pdb`.

## Consequences

- A shader change needs `winapp.yml`'s `dxil` job (or an x86_64 Linux machine with `native/windows/dxc.sh`) once,
  besides glslc and shadercross; `shaders --check` catches a forgotten DXIL.
- The Windows app is tested on WARP only: correct, not fast. A real GPU, a person's first run (SmartScreen), high-DPI
  monitors, drag and drop from Explorer and the system file dialog are not verified (see the journal's "Not verified").
- An installer (MSI or MSIX) is not in this decision: it would need a signing certificate first (an unsigned MSIX does
  not install), file associations (`.bimble`, `.bimbleview`, `.ifc`) and an uninstaller, and a WiX or MSIX packaging
  step in the release job.
