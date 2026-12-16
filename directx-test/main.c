/* DirectX 5.0 smoke test for Windows 95.
 * Exercises DirectDraw (IDirectDraw2 / IDirectDrawSurface3), Direct3D IM (IDirect3D2),
 * DirectSound (plays a short tone) and DirectInput 5 (IDirectInputDevice2A).
 * IDirectDrawSurface3, IDirect3D2 and IDirectInputDevice2 first shipped in DirectX 5,
 * so getting them proves the DX5 runtime is installed.
 *
 * Beyond creating the objects, it draws in full screen and reads the pixels back (colour fills,
 * a colour-keyed blit, page flips, palettes, a Direct3D triangle with a Z buffer), drives a
 * looping sound buffer and its controls, reads the mouse and buffered keyboard, and loads
 * Direct3D Retained Mode and DirectPlay. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>   /* WAVEFORMATEX; excluded by WIN32_LEAN_AND_MEAN */
#include <stdio.h>
#include <ddraw.h>
#include <d3d.h>
#include <dsound.h>
#include <dinput.h>
#include <dplay.h>
#include <d3drm.h>
#include <string.h>

static int g_fail = 0;

static void report(const char *what, HRESULT hr) {
    printf("  %-44s %s (0x%08lX)\n", what, SUCCEEDED(hr) ? "OK  " : "FAIL", (unsigned long)hr);
    if (FAILED(hr)) g_fail++;
}

static HWND make_window(HINSTANCE hi) {
    WNDCLASSA wc;
    ZeroMemory(&wc, sizeof wc);
    wc.lpfnWndProc = DefWindowProcA;
    wc.hInstance = hi;
    wc.lpszClassName = "DX5TestWnd";
    RegisterClassA(&wc);
    return CreateWindowA("DX5TestWnd", "DX5 test", WS_OVERLAPPEDWINDOW,
                         0, 0, 64, 64, NULL, NULL, hi, NULL);
}

static void check(const char *what, int ok) {
    printf("  %-44s %s\n", what, ok ? "OK  " : "FAIL");
    if (!ok) g_fail++;
}

/* ---------------- DirectDraw + Direct3D ---------------- */

static HRESULT WINAPI d3d_enum_cb(GUID *guid, char *desc, char *name,
                                  D3DDEVICEDESC *hal, D3DDEVICEDESC *hel, void *ctx) {
    (void)guid; (void)hel;
    (*(int *)ctx)++;
    printf("    D3D device: %-28s [%s] %s\n", name, hal->dcmColorModel ? "HAL" : "HEL", desc);
    return D3DENUMRET_OK;
}

static void test_ddraw_d3d(HWND hwnd) {
    LPDIRECTDRAW dd = NULL;
    LPDIRECTDRAW2 dd2 = NULL;
    LPDIRECTDRAWSURFACE prim = NULL;
    LPDIRECTDRAWSURFACE3 prim3 = NULL;
    LPDIRECT3D2 d3d2 = NULL;
    DDCAPS caps;
    DDSURFACEDESC sd;
    HRESULT hr;

    printf("DirectDraw / Direct3D\n");
    hr = DirectDrawCreate(NULL, &dd, NULL);
    report("DirectDrawCreate", hr);
    if (FAILED(hr)) return;

    hr = IDirectDraw_QueryInterface(dd, &IID_IDirectDraw2, (void **)&dd2);
    report("QueryInterface(IDirectDraw2)", hr);
    if (FAILED(hr)) goto out;

    hr = IDirectDraw2_SetCooperativeLevel(dd2, hwnd, DDSCL_NORMAL);
    report("SetCooperativeLevel(NORMAL)", hr);

    ZeroMemory(&caps, sizeof caps);
    caps.dwSize = sizeof caps;           /* DDCAPS_DX5 */
    hr = IDirectDraw2_GetCaps(dd2, &caps, NULL);
    report("GetCaps (DDCAPS_DX5)", hr);
    if (SUCCEEDED(hr))
        printf("    video memory: %lu KB total, %lu KB free\n",
               (unsigned long)(caps.dwVidMemTotal / 1024), (unsigned long)(caps.dwVidMemFree / 1024));

    ZeroMemory(&sd, sizeof sd);
    sd.dwSize = sizeof sd;
    hr = IDirectDraw2_GetDisplayMode(dd2, &sd);
    report("GetDisplayMode", hr);
    if (SUCCEEDED(hr))
        printf("    desktop: %lux%lu, %lu bpp\n", (unsigned long)sd.dwWidth,
               (unsigned long)sd.dwHeight, (unsigned long)sd.ddpfPixelFormat.dwRGBBitCount);

    ZeroMemory(&sd, sizeof sd);
    sd.dwSize = sizeof sd;
    sd.dwFlags = DDSD_CAPS;
    sd.ddsCaps.dwCaps = DDSCAPS_PRIMARYSURFACE;
    hr = IDirectDraw2_CreateSurface(dd2, &sd, &prim, NULL);
    report("CreateSurface(primary)", hr);
    if (SUCCEEDED(hr)) {
        hr = IDirectDrawSurface_QueryInterface(prim, &IID_IDirectDrawSurface3, (void **)&prim3);
        report("QueryInterface(IDirectDrawSurface3) [DX5]", hr);
    }

    hr = IDirectDraw2_QueryInterface(dd2, &IID_IDirect3D2, (void **)&d3d2);
    report("QueryInterface(IDirect3D2) [DX5]", hr);
    if (SUCCEEDED(hr)) {
        int n = 0;
        hr = IDirect3D2_EnumDevices(d3d2, d3d_enum_cb, &n);
        report("IDirect3D2::EnumDevices", hr);
        printf("    %d device(s); sizeof(D3DDEVICEDESC) = %u\n", n, (unsigned)sizeof(D3DDEVICEDESC));
    }

out:
    if (d3d2) IDirect3D2_Release(d3d2);
    if (prim3) IDirectDrawSurface3_Release(prim3);
    if (prim) IDirectDrawSurface_Release(prim);
    if (dd2) IDirectDraw2_Release(dd2);
    IDirectDraw_Release(dd);
}

/* ---------------- DirectSound ---------------- */

/* Verifies the tone actually plays without needing to hear it: the play cursor only
 * advances if the Win95 sound driver is consuming the buffer (i.e. feeding the emulated
 * card). Everything after the emulator's host audio backend is out of scope.
 * GetTickCount has ~55 ms granularity on Win9x, hence the loose rate tolerance. */
static void verify_playback(LPDIRECTSOUNDBUFFER buf, DWORD bytes, DWORD rate) {
    DWORD t0 = GetTickCount(), t_first = 0, t_last = 0, first = 0, last = 0;
    DWORD play, write, status = 0, now, stopped_at = 0;
    int samples = 0, backwards = 0, was_playing = 0;

    /* Sample the play cursor for ~300 ms while the 500 ms tone is playing. */
    while ((now = GetTickCount()) - t0 < 300) {
        if (SUCCEEDED(IDirectSoundBuffer_GetCurrentPosition(buf, &play, &write)) &&
            SUCCEEDED(IDirectSoundBuffer_GetStatus(buf, &status))) {
            if (status & DSBSTATUS_PLAYING) was_playing = 1;
            if (samples == 0) { first = play; t_first = now; }
            else if (play < last) backwards++;
            last = play; t_last = now;
            samples++;
        }
        Sleep(30);
    }
    printf("    play cursor: %lu -> %lu bytes over %lu ms (%d samples)\n",
           (unsigned long)first, (unsigned long)last,
           (unsigned long)(t_last - t_first), samples);
    check("Buffer status reports PLAYING", was_playing);
    check("Play cursor advancing", samples > 1 && last > first && backwards == 0);

    if (t_last - t_first >= 100 && last > first) {
        DWORD est = (DWORD)(((last - first) * 1000UL) / (t_last - t_first));
        printf("    estimated rate: %lu B/s (expected %lu)\n", (unsigned long)est, (unsigned long)rate);
        check("Playback rate plausible (0.5x-2x)", est >= rate / 2 && est <= rate * 2);
    }

    /* A non-looping buffer stops on its own at the end; wait up to 2 s from Play. */
    while ((now = GetTickCount()) - t0 < 2000) {
        if (SUCCEEDED(IDirectSoundBuffer_GetStatus(buf, &status)) && !(status & DSBSTATUS_PLAYING)) {
            stopped_at = now - t0;
            break;
        }
        Sleep(20);
    }
    if (stopped_at)
        printf("    buffer stopped after ~%lu ms (tone length %lu ms)\n",
               (unsigned long)stopped_at, (unsigned long)(bytes * 1000UL / rate));
    check("Buffer stopped by itself at end", stopped_at >= 300);
}

static void test_dsound(HWND hwnd) {
    LPDIRECTSOUND ds = NULL;
    LPDIRECTSOUNDBUFFER buf = NULL;
    DSCAPS caps;
    DSBUFFERDESC bd;
    WAVEFORMATEX wf;
    HRESULT hr;
    const DWORD rate = 22050, bytes = 22050 / 2;   /* 0.5 s, 8-bit mono */

    printf("DirectSound\n");
    hr = DirectSoundCreate(NULL, &ds, NULL);
    report("DirectSoundCreate", hr);
    if (FAILED(hr)) return;

    hr = IDirectSound_SetCooperativeLevel(ds, hwnd, DSSCL_NORMAL);
    report("SetCooperativeLevel(NORMAL)", hr);

    ZeroMemory(&caps, sizeof caps);
    caps.dwSize = sizeof caps;
    hr = IDirectSound_GetCaps(ds, &caps);
    report("GetCaps", hr);
    if (SUCCEEDED(hr))
        printf("    %s driver, %lu free HW mixing buffers\n",
               (caps.dwFlags & DSCAPS_EMULDRIVER) ? "emulated" : "native",
               (unsigned long)caps.dwFreeHwMixingAllBuffers);

    ZeroMemory(&wf, sizeof wf);
    wf.wFormatTag = WAVE_FORMAT_PCM;
    wf.nChannels = 1;
    wf.nSamplesPerSec = rate;
    wf.wBitsPerSample = 8;
    wf.nBlockAlign = 1;
    wf.nAvgBytesPerSec = rate;

    ZeroMemory(&bd, sizeof bd);
    bd.dwSize = sizeof bd;               /* 20 bytes: DX5 layout, no guid3DAlgorithm */
    bd.dwFlags = DSBCAPS_STATIC | DSBCAPS_GLOBALFOCUS;
    bd.dwBufferBytes = bytes;
    bd.lpwfxFormat = &wf;
    hr = IDirectSound_CreateSoundBuffer(ds, &bd, &buf, NULL);
    report("CreateSoundBuffer", hr);
    if (SUCCEEDED(hr)) {
        void *p1, *p2; DWORD n1, n2, i;
        hr = IDirectSoundBuffer_Lock(buf, 0, bytes, &p1, &n1, &p2, &n2, 0);
        report("Lock", hr);
        if (SUCCEEDED(hr)) {
            /* ~441 Hz square wave: 25 samples high, 25 low */
            for (i = 0; i < n1; i++) ((BYTE *)p1)[i] = ((i / 25) & 1) ? 0x60 : 0xA0;
            IDirectSoundBuffer_Unlock(buf, p1, n1, p2, n2);
            hr = IDirectSoundBuffer_Play(buf, 0, 0, 0);
            report("Play (0.5 s tone)", hr);
            if (SUCCEEDED(hr)) verify_playback(buf, bytes, rate);
        }
        IDirectSoundBuffer_Release(buf);
    }
    IDirectSound_Release(ds);
}

/* ---------------- DirectInput ---------------- */

static BOOL CALLBACK di_enum_cb(LPCDIDEVICEINSTANCEA inst, LPVOID ctx) {
    (*(int *)ctx)++;
    printf("    device: %s (type 0x%08lX)\n", inst->tszInstanceName, (unsigned long)inst->dwDevType);
    return DIENUM_CONTINUE;
}

static void test_dinput(HINSTANCE hi, HWND hwnd) {
    LPDIRECTINPUTA di = NULL;
    LPDIRECTINPUTDEVICEA kbd = NULL;
    LPDIRECTINPUTDEVICE2A kbd2 = NULL;
    HRESULT hr;
    int n = 0;

    printf("DirectInput (version 0x%04X)\n", DIRECTINPUT_VERSION);
    hr = DirectInputCreateA(hi, DIRECTINPUT_VERSION, &di, NULL);
    report("DirectInputCreateA", hr);
    if (FAILED(hr)) {
        if (hr == DIERR_OLDDIRECTINPUTVERSION || hr == DIERR_BETADIRECTINPUTVERSION)
            printf("    -> installed dinput.dll is older than DirectX 5\n");
        return;
    }

    hr = IDirectInput_EnumDevices(di, 0, di_enum_cb, &n, DIEDFL_ATTACHEDONLY);
    report("EnumDevices", hr);

    hr = IDirectInput_CreateDevice(di, &GUID_SysKeyboard, &kbd, NULL);
    report("CreateDevice(SysKeyboard)", hr);
    if (SUCCEEDED(hr)) {
        BYTE keys[256];
        report("SetDataFormat(c_dfDIKeyboard)", IDirectInputDevice_SetDataFormat(kbd, &c_dfDIKeyboard));
        report("SetCooperativeLevel", IDirectInputDevice_SetCooperativeLevel(kbd, hwnd,
                                       DISCL_NONEXCLUSIVE | DISCL_BACKGROUND));
        hr = IDirectInputDevice_QueryInterface(kbd, &IID_IDirectInputDevice2A, (void **)&kbd2);
        report("QueryInterface(IDirectInputDevice2A) [DX5]", hr);
        hr = IDirectInputDevice_Acquire(kbd);
        report("Acquire", hr);
        if (SUCCEEDED(hr)) {
            report("GetDeviceState", IDirectInputDevice_GetDeviceState(kbd, sizeof keys, keys));
            IDirectInputDevice_Unacquire(kbd);
        }
        if (kbd2) IDirectInputDevice2_Release(kbd2);
        IDirectInputDevice_Release(kbd);
    }
    IDirectInput_Release(di);
}

/* ---------------- full-screen DirectDraw and Direct3D rendering ---------------- */

/* One pixel of a locked surface, or 0xDEADBEEF if it cannot be locked. */
static DWORD read_pixel(LPDIRECTDRAWSURFACE surf, DWORD x, DWORD y) {
    DDSURFACEDESC sd;
    DWORD value = 0xDEADBEEFUL;
    ZeroMemory(&sd, sizeof sd);
    sd.dwSize = sizeof sd;
    if (FAILED(IDirectDrawSurface_Lock(surf, NULL, &sd, DDLOCK_WAIT, NULL)))
        return value;
    {
        const BYTE *row = (const BYTE *)sd.lpSurface + y * sd.lPitch;
        if (sd.ddpfPixelFormat.dwRGBBitCount == 8) value = row[x];
        else value = ((const WORD *)row)[x];
    }
    IDirectDrawSurface_Unlock(surf, NULL);
    return value;
}

static HRESULT fill(LPDIRECTDRAWSURFACE surf, RECT *rect, DWORD colour) {
    DDBLTFX fx;
    ZeroMemory(&fx, sizeof fx);
    fx.dwSize = sizeof fx;
    fx.dwFillColor = colour;
    return IDirectDrawSurface_Blt(surf, rect, NULL, NULL, DDBLT_COLORFILL | DDBLT_WAIT, &fx);
}

static HRESULT offscreen(LPDIRECTDRAW2 dd, DWORD w, DWORD h, DWORD caps, LPDIRECTDRAWSURFACE *out) {
    DDSURFACEDESC sd;
    ZeroMemory(&sd, sizeof sd);
    sd.dwSize = sizeof sd;
    sd.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT;
    sd.dwWidth = w;
    sd.dwHeight = h;
    sd.ddsCaps.dwCaps = DDSCAPS_OFFSCREENPLAIN | caps;
    return IDirectDraw2_CreateSurface(dd, &sd, out, NULL);
}

/* Primary surface with one back buffer: draw, verify, flip, verify. */
static void test_flip_and_blit(LPDIRECTDRAW2 dd, DWORD bpp, DWORD colour_a, DWORD colour_b) {
    LPDIRECTDRAWSURFACE prim = NULL, back = NULL, sprite = NULL;
    DDSURFACEDESC sd;
    DDSCAPS scaps;
    DDCOLORKEY key;
    RECT r;
    HRESULT hr;

    ZeroMemory(&sd, sizeof sd);
    sd.dwSize = sizeof sd;
    sd.dwFlags = DDSD_CAPS | DDSD_BACKBUFFERCOUNT;
    sd.ddsCaps.dwCaps = DDSCAPS_PRIMARYSURFACE | DDSCAPS_FLIP | DDSCAPS_COMPLEX;
    sd.dwBackBufferCount = 1;
    hr = IDirectDraw2_CreateSurface(dd, &sd, &prim, NULL);
    report("CreateSurface(flipping primary)", hr);
    if (FAILED(hr)) return;

    ZeroMemory(&scaps, sizeof scaps);
    scaps.dwCaps = DDSCAPS_BACKBUFFER;
    hr = IDirectDrawSurface_GetAttachedSurface(prim, &scaps, &back);
    report("GetAttachedSurface(back buffer)", hr);
    if (FAILED(hr)) goto out;

    report("Blt colour fill", fill(back, NULL, colour_a));
    check("Filled pixel reads back", read_pixel(back, 10, 10) == colour_a);

    hr = offscreen(dd, 32, 32, 0, &sprite);
    report("CreateSurface(sprite)", hr);
    if (SUCCEEDED(hr)) {
        /* left half is the transparent colour 0, right half is colour_b */
        fill(sprite, NULL, 0);
        r.left = 16; r.top = 0; r.right = 32; r.bottom = 32;
        fill(sprite, &r, colour_b);
        key.dwColorSpaceLowValue = key.dwColorSpaceHighValue = 0;
        report("SetColorKey", IDirectDrawSurface_SetColorKey(sprite, DDCKEY_SRCBLT, &key));
        report("BltFast with source colour key",
               IDirectDrawSurface_BltFast(back, 100, 100, sprite, NULL,
                                          DDBLTFAST_SRCCOLORKEY | DDBLTFAST_WAIT));
        check("Keyed half left the background", read_pixel(back, 105, 105) == colour_a);
        check("Opaque half was copied", read_pixel(back, 125, 105) == colour_b);
        IDirectDrawSurface_Release(sprite);
    }

    report("Flip", IDirectDrawSurface_Flip(prim, NULL, DDFLIP_WAIT));
    check("Flipped frame is on the primary", read_pixel(prim, 125, 105) == colour_b
                                             && read_pixel(prim, 10, 10) == colour_a);
    report("WaitForVerticalBlank", IDirectDraw2_WaitForVerticalBlank(dd, DDWAITVB_BLOCKBEGIN, NULL));
    printf("    (%lu bpp flip chain done)\n", (unsigned long)bpp);
out:
    IDirectDrawSurface_Release(prim);
}

static void test_palette(LPDIRECTDRAW2 dd) {
    LPDIRECTDRAWPALETTE pal = NULL;
    PALETTEENTRY pe[256], got[256];
    HRESULT hr;
    int i;

    for (i = 0; i < 256; i++) {
        pe[i].peRed = (BYTE)i; pe[i].peGreen = (BYTE)(255 - i); pe[i].peBlue = (BYTE)(i ^ 0x55);
        pe[i].peFlags = 0;
    }
    hr = IDirectDraw2_CreatePalette(dd, DDPCAPS_8BIT | DDPCAPS_ALLOW256, pe, &pal, NULL);
    report("CreatePalette", hr);
    if (FAILED(hr)) return;
    hr = IDirectDrawPalette_GetEntries(pal, 0, 0, 256, got);
    report("Palette GetEntries", hr);
    check("All 256 entries read back", SUCCEEDED(hr) && memcmp(pe, got, sizeof pe) == 0);
    IDirectDrawPalette_Release(pal);
}

/* Render one red triangle over a blue background with the RGB software rasteriser. */
static void test_d3d_render(LPDIRECTDRAW2 dd) {
    LPDIRECTDRAWSURFACE target = NULL, zbuf = NULL;
    LPDIRECT3D2 d3d = NULL;
    LPDIRECT3DDEVICE2 dev = NULL;
    LPDIRECT3DVIEWPORT2 view = NULL;
    LPDIRECT3DMATERIAL2 mat = NULL;
    D3DMATERIALHANDLE handle = 0;
    D3DMATERIAL material;
    D3DVIEWPORT2 vp;
    D3DTLVERTEX v[3];
    D3DRECT rect;
    DDSURFACEDESC sd;
    HRESULT hr;
    int i;

    hr = offscreen(dd, 128, 128, DDSCAPS_3DDEVICE | DDSCAPS_SYSTEMMEMORY, &target);
    report("CreateSurface(3D target)", hr);
    if (FAILED(hr)) return;
    ZeroMemory(&sd, sizeof sd);
    sd.dwSize = sizeof sd;
    sd.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_ZBUFFERBITDEPTH;
    sd.dwWidth = sd.dwHeight = 128;
    sd.dwZBufferBitDepth = 16;
    sd.ddsCaps.dwCaps = DDSCAPS_ZBUFFER | DDSCAPS_SYSTEMMEMORY;
    hr = IDirectDraw2_CreateSurface(dd, &sd, &zbuf, NULL);
    report("CreateSurface(Z buffer)", hr);
    if (FAILED(hr)) goto out;
    report("AddAttachedSurface(Z buffer)", IDirectDrawSurface_AddAttachedSurface(target, zbuf));

    hr = IDirectDraw2_QueryInterface(dd, &IID_IDirect3D2, (void **)&d3d);
    report("QueryInterface(IDirect3D2)", hr);
    if (FAILED(hr)) goto out;
    hr = IDirect3D2_CreateDevice(d3d, &IID_IDirect3DRGBDevice, target, &dev);
    report("CreateDevice(RGB emulation)", hr);
    if (FAILED(hr)) goto out;

    hr = IDirect3D2_CreateViewport(d3d, &view, NULL);
    report("CreateViewport", hr);
    if (FAILED(hr)) goto out;
    report("AddViewport", IDirect3DDevice2_AddViewport(dev, view));
    ZeroMemory(&vp, sizeof vp);
    vp.dwSize = sizeof vp;
    vp.dwWidth = vp.dwHeight = 128;
    vp.dvClipX = -1.0f; vp.dvClipY = 1.0f; vp.dvClipWidth = 2.0f; vp.dvClipHeight = 2.0f;
    vp.dvMaxZ = 1.0f;
    report("SetViewport2", IDirect3DViewport2_SetViewport2(view, &vp));
    report("SetCurrentViewport", IDirect3DDevice2_SetCurrentViewport(dev, view));

    hr = IDirect3D2_CreateMaterial(d3d, &mat, NULL);
    report("CreateMaterial", hr);
    if (FAILED(hr)) goto out;
    ZeroMemory(&material, sizeof material);
    material.dwSize = sizeof material;
    material.diffuse.b = 1.0f;
    report("SetMaterial", IDirect3DMaterial2_SetMaterial(mat, &material));
    report("Material GetHandle", IDirect3DMaterial2_GetHandle(mat, dev, &handle));
    report("SetBackground", IDirect3DViewport2_SetBackground(view, handle));
    rect.x1 = rect.y1 = 0; rect.x2 = rect.y2 = 128;
    report("Viewport Clear (target + Z)",
           IDirect3DViewport2_Clear(view, 1, &rect, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER));

    ZeroMemory(v, sizeof v);
    v[0].sx = 64.0f;  v[0].sy = 16.0f;
    v[1].sx = 112.0f; v[1].sy = 112.0f;
    v[2].sx = 16.0f;  v[2].sy = 112.0f;
    for (i = 0; i < 3; i++) {
        v[i].sz = 0.5f;
        v[i].rhw = 1.0f;
        v[i].color = 0x00FF0000UL;
    }
    report("BeginScene", IDirect3DDevice2_BeginScene(dev));
    report("DrawPrimitive(triangle)",
           IDirect3DDevice2_DrawPrimitive(dev, D3DPT_TRIANGLELIST, D3DVT_TLVERTEX, v, 3, D3DDP_WAIT));
    report("EndScene", IDirect3DDevice2_EndScene(dev));
    {
        DWORD middle = read_pixel(target, 64, 80), corner = read_pixel(target, 4, 4);
        printf("    triangle pixel 0x%04lX, background pixel 0x%04lX\n",
               (unsigned long)middle, (unsigned long)corner);
        /* RGB565 or RGB555: red is the top colour field, blue the bottom five bits */
        check("Triangle pixel is red", (middle & 0x001F) == 0 && (middle & 0x7C00) != 0);
        check("Background pixel is blue", corner == 0x001F);
    }
out:
    if (mat) IDirect3DMaterial2_Release(mat);
    if (view) IDirect3DViewport2_Release(view);
    if (dev) IDirect3DDevice2_Release(dev);
    if (d3d) IDirect3D2_Release(d3d);
    if (zbuf) IDirectDrawSurface_Release(zbuf);
    if (target) IDirectDrawSurface_Release(target);
}

static HRESULT WINAPI count_mode(LPDDSURFACEDESC desc, LPVOID ctx) {
    (void)desc;
    (*(int *)ctx)++;
    return DDENUMRET_OK;
}

static void test_fullscreen(HWND hwnd) {
    LPDIRECTDRAW dd1 = NULL;
    LPDIRECTDRAW2 dd = NULL;
    HRESULT hr;
    int modes = 0;

    printf("DirectDraw full screen / Direct3D rendering\n");
    hr = DirectDrawCreate(NULL, &dd1, NULL);
    report("DirectDrawCreate", hr);
    if (FAILED(hr)) return;
    hr = IDirectDraw_QueryInterface(dd1, &IID_IDirectDraw2, (void **)&dd);
    report("QueryInterface(IDirectDraw2)", hr);
    if (FAILED(hr)) goto out;

    hr = IDirectDraw2_EnumDisplayModes(dd, 0, NULL, &modes, count_mode);
    report("EnumDisplayModes", hr);
    printf("    %d display modes\n", modes);
    check("At least one display mode", modes > 0);

    ShowWindow(hwnd, SW_SHOW);
    hr = IDirectDraw2_SetCooperativeLevel(dd, hwnd, DDSCL_EXCLUSIVE | DDSCL_FULLSCREEN);
    report("SetCooperativeLevel(EXCLUSIVE)", hr);
    if (FAILED(hr)) goto out;

    hr = IDirectDraw2_SetDisplayMode(dd, 640, 480, 8, 0, 0);
    report("SetDisplayMode 640x480x8", hr);
    if (SUCCEEDED(hr)) {
        test_palette(dd);
        test_flip_and_blit(dd, 8, 7, 200);
    }
    hr = IDirectDraw2_SetDisplayMode(dd, 640, 480, 16, 0, 0);
    report("SetDisplayMode 640x480x16", hr);
    if (SUCCEEDED(hr)) {
        test_flip_and_blit(dd, 16, 0x07E0, 0xFFFF);
        test_d3d_render(dd);
    }
    report("RestoreDisplayMode", IDirectDraw2_RestoreDisplayMode(dd));
    report("SetCooperativeLevel(NORMAL)", IDirectDraw2_SetCooperativeLevel(dd, hwnd, DDSCL_NORMAL));
out:
    ShowWindow(hwnd, SW_HIDE);
    if (dd) IDirectDraw2_Release(dd);
    IDirectDraw_Release(dd1);
}

/* ---------------- DirectSound controls and looping ---------------- */

static void test_dsound_controls(HWND hwnd) {
    LPDIRECTSOUND ds = NULL;
    LPDIRECTSOUNDBUFFER primary = NULL, buf = NULL, dup = NULL;
    DSBUFFERDESC bd;
    WAVEFORMATEX wf;
    DWORD play = 0, write = 0, last = 0, status = 0, freq = 0, t0;
    LONG volume = 0, pan = 0;
    int wraps = 0;
    void *p1, *p2;
    DWORD n1, n2;
    HRESULT hr;

    printf("DirectSound controls\n");
    hr = DirectSoundCreate(NULL, &ds, NULL);
    report("DirectSoundCreate", hr);
    if (FAILED(hr)) return;
    report("SetCooperativeLevel(PRIORITY)", IDirectSound_SetCooperativeLevel(ds, hwnd, DSSCL_PRIORITY));

    ZeroMemory(&wf, sizeof wf);
    wf.wFormatTag = WAVE_FORMAT_PCM;
    wf.nChannels = 2;
    wf.nSamplesPerSec = 22050;
    wf.wBitsPerSample = 16;
    wf.nBlockAlign = 4;
    wf.nAvgBytesPerSec = 22050 * 4;

    ZeroMemory(&bd, sizeof bd);
    bd.dwSize = sizeof bd;
    bd.dwFlags = DSBCAPS_PRIMARYBUFFER;
    hr = IDirectSound_CreateSoundBuffer(ds, &bd, &primary, NULL);
    report("CreateSoundBuffer(primary)", hr);
    if (SUCCEEDED(hr))
        report("Primary SetFormat (22 kHz 16-bit stereo)", IDirectSoundBuffer_SetFormat(primary, &wf));

    ZeroMemory(&bd, sizeof bd);
    bd.dwSize = sizeof bd;
    bd.dwFlags = DSBCAPS_STATIC | DSBCAPS_CTRLVOLUME | DSBCAPS_CTRLPAN | DSBCAPS_CTRLFREQUENCY
                 | DSBCAPS_GLOBALFOCUS;
    bd.dwBufferBytes = wf.nAvgBytesPerSec / 5; /* 0.2 s */
    bd.lpwfxFormat = &wf;
    hr = IDirectSound_CreateSoundBuffer(ds, &bd, &buf, NULL);
    report("CreateSoundBuffer(16-bit stereo)", hr);
    if (FAILED(hr)) goto out;
    hr = IDirectSoundBuffer_Lock(buf, 0, bd.dwBufferBytes, &p1, &n1, &p2, &n2, 0);
    report("Lock", hr);
    if (SUCCEEDED(hr)) {
        DWORD i;
        for (i = 0; i < n1 / 2; i++) ((short *)p1)[i] = (short)(((i / 100) & 1) ? 6000 : -6000);
        report("Unlock", IDirectSoundBuffer_Unlock(buf, p1, n1, p2, n2));
    }

    report("SetVolume", IDirectSoundBuffer_SetVolume(buf, -1000));
    IDirectSoundBuffer_GetVolume(buf, &volume);
    check("Volume reads back", volume == -1000);
    report("SetPan", IDirectSoundBuffer_SetPan(buf, 2000));
    IDirectSoundBuffer_GetPan(buf, &pan);
    check("Pan reads back", pan == 2000);
    report("SetFrequency", IDirectSoundBuffer_SetFrequency(buf, 11025));
    IDirectSoundBuffer_GetFrequency(buf, &freq);
    check("Frequency reads back", freq == 11025);
    report("SetFrequency(original)", IDirectSoundBuffer_SetFrequency(buf, DSBFREQUENCY_ORIGINAL));

    report("SetCurrentPosition", IDirectSoundBuffer_SetCurrentPosition(buf, 0));
    report("Play (looping)", IDirectSoundBuffer_Play(buf, 0, 0, DSBPLAY_LOOPING));
    for (t0 = GetTickCount(); GetTickCount() - t0 < 1000; Sleep(20)) {
        if (SUCCEEDED(IDirectSoundBuffer_GetCurrentPosition(buf, &play, &write))) {
            if (play < last) wraps++;
            last = play;
        }
    }
    IDirectSoundBuffer_GetStatus(buf, &status);
    printf("    play cursor wrapped %d times in 1 s (0.2 s buffer)\n", wraps);
    check("Still playing and looping", (status & DSBSTATUS_LOOPING) && (status & DSBSTATUS_PLAYING));
    check("Play cursor wrapped", wraps >= 2);

    hr = IDirectSound_DuplicateSoundBuffer(ds, buf, &dup);
    report("DuplicateSoundBuffer", hr);
    if (SUCCEEDED(hr)) {
        report("Play duplicate at the same time", IDirectSoundBuffer_Play(dup, 0, 0, 0));
        Sleep(100);
        IDirectSoundBuffer_Stop(dup);
        IDirectSoundBuffer_Release(dup);
    }
    report("Stop", IDirectSoundBuffer_Stop(buf));
    IDirectSoundBuffer_GetStatus(buf, &status);
    check("Status reports stopped", !(status & DSBSTATUS_PLAYING));
out:
    if (buf) IDirectSoundBuffer_Release(buf);
    if (primary) IDirectSoundBuffer_Release(primary);
    IDirectSound_Release(ds);
}

/* ---------------- DirectInput mouse and buffered keyboard ---------------- */

static BOOL CALLBACK count_object(LPCDIDEVICEOBJECTINSTANCEA obj, LPVOID ctx) {
    (void)obj;
    (*(int *)ctx)++;
    return DIENUM_CONTINUE;
}

static void test_dinput_devices(HINSTANCE hi, HWND hwnd) {
    LPDIRECTINPUTA di = NULL;
    LPDIRECTINPUTDEVICEA mouse = NULL, kbd = NULL;
    DIMOUSESTATE state;
    DIPROPDWORD prop;
    DIDEVICEOBJECTDATA events[16];
    DWORD count = 16;
    HRESULT hr;
    int objects = 0;

    printf("DirectInput mouse and buffered keyboard\n");
    hr = DirectInputCreateA(hi, DIRECTINPUT_VERSION, &di, NULL);
    report("DirectInputCreateA", hr);
    if (FAILED(hr)) return;

    hr = IDirectInput_CreateDevice(di, &GUID_SysMouse, &mouse, NULL);
    report("CreateDevice(SysMouse)", hr);
    if (SUCCEEDED(hr)) {
        report("SetDataFormat(c_dfDIMouse)", IDirectInputDevice_SetDataFormat(mouse, &c_dfDIMouse));
        report("SetCooperativeLevel", IDirectInputDevice_SetCooperativeLevel(mouse, hwnd,
                                       DISCL_NONEXCLUSIVE | DISCL_BACKGROUND));
        report("Acquire", IDirectInputDevice_Acquire(mouse));
        report("GetDeviceState", IDirectInputDevice_GetDeviceState(mouse, sizeof state, &state));
        IDirectInputDevice_Unacquire(mouse);
        IDirectInputDevice_Release(mouse);
    }

    hr = IDirectInput_CreateDevice(di, &GUID_SysKeyboard, &kbd, NULL);
    report("CreateDevice(SysKeyboard)", hr);
    if (SUCCEEDED(hr)) {
        hr = IDirectInputDevice_EnumObjects(kbd, count_object, &objects, DIDFT_ALL);
        report("EnumObjects", hr);
        printf("    keyboard reports %d objects\n", objects);
        check("Keyboard has keys", objects >= 80);
        report("SetDataFormat(c_dfDIKeyboard)", IDirectInputDevice_SetDataFormat(kbd, &c_dfDIKeyboard));
        ZeroMemory(&prop, sizeof prop);
        prop.diph.dwSize = sizeof prop;
        prop.diph.dwHeaderSize = sizeof prop.diph;
        prop.diph.dwHow = DIPH_DEVICE;
        prop.dwData = 16;
        report("SetProperty(buffer size)",
               IDirectInputDevice_SetProperty(kbd, DIPROP_BUFFERSIZE, &prop.diph));
        report("SetCooperativeLevel", IDirectInputDevice_SetCooperativeLevel(kbd, hwnd,
                                       DISCL_NONEXCLUSIVE | DISCL_BACKGROUND));
        report("Acquire", IDirectInputDevice_Acquire(kbd));
        report("GetDeviceData (buffered)",
               IDirectInputDevice_GetDeviceData(kbd, sizeof events[0], events, &count, 0));
        IDirectInputDevice_Unacquire(kbd);
        IDirectInputDevice_Release(kbd);
    }
    IDirectInput_Release(di);
}

/* ---------------- Retained Mode and DirectPlay ---------------- */

static BOOL WINAPI count_provider(LPGUID guid, LPSTR name, DWORD major, DWORD minor, LPVOID ctx) {
    (void)guid; (void)major; (void)minor;
    (*(int *)ctx)++;
    printf("    service provider: %s\n", name);
    return TRUE;
}

static void test_rm_and_play(void) {
    LPDIRECT3DRM rm = NULL;
    int providers = 0;
    HRESULT hr;

    printf("Direct3D Retained Mode / DirectPlay\n");
    hr = Direct3DRMCreate(&rm);
    report("Direct3DRMCreate", hr);
    if (SUCCEEDED(hr)) {
        void *rm2 = NULL;
        hr = IDirect3DRM_QueryInterface(rm, &IID_IDirect3DRM2, &rm2);
        report("QueryInterface(IDirect3DRM2) [DX5]", hr);
        if (SUCCEEDED(hr)) IDirect3DRM_Release((IDirect3DRM *)rm2);
        IDirect3DRM_Release(rm);
    }
    hr = DirectPlayEnumerateA(count_provider, &providers);
    report("DirectPlayEnumerateA", hr);
    check("At least one service provider", providers > 0);
}

int main(void) {
    HINSTANCE hi = GetModuleHandleA(NULL);
    HWND hwnd = make_window(hi);

    printf("DirectX 5.0 smoke test\n\n");
    if (!hwnd) { printf("CreateWindow failed\n"); return 1; }

    test_ddraw_d3d(hwnd);
    test_dsound(hwnd);
    test_dinput(hi, hwnd);
    test_fullscreen(hwnd);
    test_dsound_controls(hwnd);
    test_dinput_devices(hi, hwnd);
    test_rm_and_play();

    printf("\n%s: %d failure(s)\n", g_fail ? "FAILED" : "PASSED", g_fail);
    DestroyWindow(hwnd);
    printf("Press Enter to exit.\n");
    getchar();
    return g_fail ? 1 : 0;
}
